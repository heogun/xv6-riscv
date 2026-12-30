// Sv39 페이지 테이블을 만들고 가상 주소를 물리 주소로 변환한다.
// kvm 계열은 커널 공용 매핑을, uvm 계열은 프로세스별 사용자 매핑을 관리한다.

#include "param.h"
#include "types.h"
#include "memlayout.h"
#include "elf.h"
#include "riscv.h"
#include "defs.h"
#include "spinlock.h"
#include "proc.h"
#include "fs.h"

// 모든 하트가 공유하는 커널 페이지 테이블의 루트다.
pagetable_t kernel_pagetable;

extern char etext[]; // kernel.ld가 정한 커널 코드의 끝

extern char trampoline[]; // trampoline.S의 시작 심벌

// 장치와 RAM은 가상 주소가 물리 주소와 같도록 직접 매핑한다.
// 트램펄린과 커널 스택에는 별도의 높은 가상 주소를 배정한다.
pagetable_t
kvmmake(void)
{
  pagetable_t kpgtbl;

  kpgtbl = (pagetable_t)kalloc();
  memset(kpgtbl, 0, PGSIZE);

  // 직렬 포트 레지스터
  kvmmap(kpgtbl, UART0, UART0, PGSIZE, PTE_R | PTE_W);

  // VirtIO 디스크의 메모리 매핑 레지스터
  kvmmap(kpgtbl, VIRTIO0, VIRTIO0, PGSIZE, PTE_R | PTE_W);

  // 플랫폼 인터럽트 제어기
  kvmmap(kpgtbl, PLIC, PLIC, 0x4000000, PTE_R | PTE_W);

  // 커널 코드에는 읽기와 실행만 허용한다.
  kvmmap(kpgtbl, KERNBASE, KERNBASE, (uint64)etext - KERNBASE, PTE_R | PTE_X);

  // 커널 데이터와 나머지 RAM에는 읽기와 쓰기를 허용한다.
  kvmmap(kpgtbl, (uint64)etext, (uint64)etext, PHYSTOP - (uint64)etext,
         PTE_R | PTE_W);

  // 트랩 진입과 복귀에 쓰는 트램펄린을 가장 높은 가상 페이지에 매핑한다.
  kvmmap(kpgtbl, TRAMPOLINE, (uint64)trampoline, PGSIZE, PTE_R | PTE_X);

  // 프로세스마다 보호 페이지를 사이에 두고 커널 스택을 배치한다.
  proc_mapstacks(kpgtbl);

  return kpgtbl;
}

// 부팅 중에 커널 매핑을 추가한다. 이 단계에서 실패하면 부팅을 계속할 수 없다.
// 주소 변환을 켜고 TLB를 비우는 작업은 kvminithart()가 맡는다.
void
kvmmap(pagetable_t kpgtbl, uint64 va, uint64 pa, uint64 sz, int perm)
{
  if (mappages(kpgtbl, va, sz, pa, perm) != 0)
    panic("kvmmap");
}

// 부팅을 담당한 하트가 공용 페이지 테이블을 한 번 만든다.
void
kvminit(void)
{
  kernel_pagetable = kvmmake();
}

// 각 하트는 자신의 satp에 공용 루트 페이지 번호와 Sv39 모드를 설정한다.
void
kvminithart()
{
  // 앞서 쓴 페이지 테이블 내용이 이후 주소 변환에 반영되도록 한다.
  sfence_vma();

  w_satp(MAKE_SATP(kernel_pagetable));

  // 이전 페이지 테이블의 변환 결과가 남지 않도록 이 하트의 TLB를 비운다.
  sfence_vma();
}

// 가상 주소 va에 해당하는 마지막 단계의 페이지 테이블 항목(PTE) 주소를 찾는다.
// alloc이 참이면 경로에 없는 중간 테이블을 만든다.
// 데이터 페이지는 할당하지 않는다.
// Sv39에서 한 테이블은 64비트 항목 512개를 담는다.
// 가상 주소를 다음과 같이 나눈다.
//   63..39  xv6에서는 모두 0
//   38..30  2단계 인덱스(루트)
//   29..21  1단계 인덱스
//   20..12  0단계 인덱스(최종 항목)
//   11..0   페이지 안의 바이트 오프셋
pte_t *
walk(pagetable_t pagetable, uint64 va, int alloc)
{
  if (va >= MAXVA)
    panic("walk");

  for (int level = 2; level > 0; level--) {
    pte_t *pte = &pagetable[PX(level, va)];
    if (*pte & PTE_V) {
      // 커널은 RAM을 직접 매핑하므로 물리 주소를 그대로 포인터로 쓸 수 있다.
      pagetable = (pagetable_t)PTE2PA(*pte);
    } else {
      if (!alloc || (pagetable = (pde_t *)kalloc()) == 0)
        return 0;
      memset(pagetable, 0, PGSIZE);
      // R·W·X가 모두 0인 유효 항목은 다음 단계의 테이블을 가리킨다.
      *pte = PA2PTE(pagetable) | PTE_V;
    }
  }
  return &pagetable[PX(0, va)];
}

// 사용자가 접근할 수 있는 페이지의 물리 시작 주소를 반환한다.
// 매핑이 없거나 사용자 접근 권한이 없으면 0이다.
// 페이지 안의 오프셋은 호출자가 더한다.
uint64
walkaddr(pagetable_t pagetable, uint64 va)
{
  pte_t *pte;
  uint64 pa;

  if (va >= MAXVA)
    return 0;

  pte = walk(pagetable, va, 0);
  if (pte == 0)
    return 0;
  if ((*pte & PTE_V) == 0)
    return 0;
  if ((*pte & PTE_U) == 0)
    return 0;
  pa = PTE2PA(*pte);
  return pa;
}

// va에서 시작하는 가상 페이지들을 pa에서 시작하는
// 물리 페이지들에 차례로 연결한다.
// va와 size는 페이지 경계에 맞춰야 한다.
// 이미 유효한 매핑을 덮어쓰면 커널 오류다.
// 성공하면 0, 중간 테이블 할당에 실패하면 -1을 반환한다.
int
mappages(pagetable_t pagetable, uint64 va, uint64 size, uint64 pa, int perm)
{
  uint64 a, last;
  pte_t *pte;

  if ((va % PGSIZE) != 0)
    panic("mappages: va not aligned");

  if ((size % PGSIZE) != 0)
    panic("mappages: size not aligned");

  if (size == 0)
    panic("mappages: size");

  a = va;
  last = va + size - PGSIZE;
  for (;;) {
    if ((pte = walk(pagetable, a, 1)) == 0)
      return -1;
    if (*pte & PTE_V)
      panic("mappages: remap");
    *pte = PA2PTE(pa) | perm | PTE_V;
    if (a == last)
      break;
    a += PGSIZE;
    pa += PGSIZE;
  }
  return 0;
}

// 모든 항목이 비어 있는 사용자 페이지 테이블의 루트를 만든다.
// 메모리가 부족하면 0을 반환한다.
pagetable_t
uvmcreate()
{
  pagetable_t pagetable;
  pagetable = (pagetable_t)kalloc();
  if (pagetable == 0)
    return 0;
  memset(pagetable, 0, PGSIZE);
  return pagetable;
}

// 페이지 경계에 맞춘 va부터 npages개의 매핑을 지운다.
// 지연 할당으로 아직 매핑되지 않은 페이지는 건너뛴다.
// do_free가 참일 때만 연결된 물리 페이지도 반환한다.
void
uvmunmap(pagetable_t pagetable, uint64 va, uint64 npages, int do_free)
{
  uint64 a;
  pte_t *pte;

  if ((va % PGSIZE) != 0)
    panic("uvmunmap: not aligned");

  for (a = va; a < va + npages * PGSIZE; a += PGSIZE) {
    if ((pte = walk(pagetable, a, 0)) == 0) // 중간 테이블이 없음
      continue;
    if ((*pte & PTE_V) == 0) // 물리 페이지가 없음
      continue;
    if (do_free) {
      uint64 pa = PTE2PA(*pte);
      kfree((void *)pa);
    }
    *pte = 0;
  }
}

// oldsz부터 newsz까지 새로 필요한 페이지를 할당하고 0으로 채운다.
// 크기는 바이트 단위다. 실패하면 이번에 추가한 페이지를 회수하고 0을 반환한다.
uint64
uvmalloc(pagetable_t pagetable, uint64 oldsz, uint64 newsz, int xperm)
{
  char *mem;
  uint64 a;

  if (newsz < oldsz)
    return oldsz;

  oldsz = PGROUNDUP(oldsz);
  for (a = oldsz; a < newsz; a += PGSIZE) {
    mem = kalloc();
    if (mem == 0) {
      uvmdealloc(pagetable, a, oldsz);
      return 0;
    }
    memset(mem, 0, PGSIZE);
    if (mappages(pagetable, a, PGSIZE, (uint64)mem, PTE_R | PTE_U | xperm) !=
        0) {
      // 방금 할당한 페이지는 아직 매핑되지 않아 직접 반환해야 한다.
      kfree(mem);
      uvmdealloc(pagetable, a, oldsz);
      return 0;
    }
  }
  return newsz;
}

// 프로세스 크기를 줄이고 남은 크기를 반환한다. 늘리는 요청은 무시한다.
// newsz가 페이지 중간이면 그 페이지는 남겨 두고 다음 페이지부터 해제한다.
uint64
uvmdealloc(pagetable_t pagetable, uint64 oldsz, uint64 newsz)
{
  if (newsz >= oldsz)
    return oldsz;

  if (PGROUNDUP(newsz) < PGROUNDUP(oldsz)) {
    int npages = (PGROUNDUP(oldsz) - PGROUNDUP(newsz)) / PGSIZE;
    uvmunmap(pagetable, PGROUNDUP(newsz), npages, 1);
  }

  return newsz;
}

// 하위 테이블부터 재귀적으로 해제한다. 데이터 페이지 매핑은 미리 제거해야 한다.
void
freewalk(pagetable_t pagetable)
{
  // 한 테이블에 들어 있는 2의 9제곱 개 항목을 순회한다.
  for (int i = 0; i < 512; i++) {
    pte_t pte = pagetable[i];
    if ((pte & PTE_V) && (pte & (PTE_R | PTE_W | PTE_X)) == 0) {
      // 유효하지만 접근 권한이 없으므로 하위 테이블을 가리킨다.
      uint64 child = PTE2PA(pte);
      freewalk((pagetable_t)child);
      pagetable[i] = 0;
    } else if (pte & PTE_V) {
      panic("freewalk: leaf");
    }
  }
  kfree((void *)pagetable);
}

// 사용자 데이터 페이지를 먼저 회수한 뒤 빈 페이지 테이블을 해제한다.
void
uvmfree(pagetable_t pagetable, uint64 sz)
{
  if (sz > 0)
    uvmunmap(pagetable, 0, PGROUNDUP(sz) / PGSIZE, 1);
  freewalk(pagetable);
}

// fork를 위해 부모가 실제로 할당한 페이지만 자식에게 복사한다.
// 가상 주소와 권한은 같지만 물리 페이지가 달라 이후
// 쓰기는 서로에게 보이지 않는다.
// 성공하면 0, 실패하면 지금까지 복사한 페이지를 회수하고 -1을 반환한다.
int
uvmcopy(pagetable_t old, pagetable_t new, uint64 sz)
{
  pte_t *pte;
  uint64 pa, i;
  uint flags;
  char *mem;

  for (i = 0; i < sz; i += PGSIZE) {
    if ((pte = walk(old, i, 0)) == 0)
      continue; // 중간 테이블이 없는 구간
    if ((*pte & PTE_V) == 0)
      continue; // 아직 접근하지 않은 페이지
    pa = PTE2PA(*pte);
    flags = PTE_FLAGS(*pte);
    if ((mem = kalloc()) == 0)
      goto err;
    memmove(mem, (char *)pa, PGSIZE);
    if (mappages(new, i, PGSIZE, (uint64)mem, flags) != 0) {
      kfree(mem);
      goto err;
    }
  }
  return 0;

err:
  uvmunmap(new, 0, i / PGSIZE, 1);
  return -1;
}

// 매핑은 유지하고 사용자 접근 권한만 없앤다.
// exec가 스택 아래 보호 페이지를 만들 때 쓴다.
void
uvmclear(pagetable_t pagetable, uint64 va)
{
  pte_t *pte;

  pte = walk(pagetable, va, 0);
  if (pte == 0)
    panic("uvmclear");
  *pte &= ~PTE_U;
}

// 커널의 src에서 사용자 주소 dstva로 len바이트를 복사한다.
// 가상 주소가 연속이어도 물리 페이지는 떨어져 있을 수
// 있어 페이지마다 다시 변환한다.
// 성공하면 0, 주소 변환이나 권한 검사에 실패하면 -1을 반환한다.
int
copyout(pagetable_t pagetable, uint64 psz, uint64 dstva, char *src, uint64 len)
{
  uint64 n, va0, pa0;
  pte_t *pte;

  while (len > 0) {
    va0 = PGROUNDDOWN(dstva);
    if (va0 >= MAXVA)
      return -1;

    pa0 = walkaddr(pagetable, va0);
    if (pa0 == 0) {
      // 커널이 사용자 대신 처음 접근하는 경우에도 지연 할당을 처리한다.
      if ((pa0 = vmfault(pagetable, psz, va0, 0)) == 0) {
        return -1;
      }
    }

    pte = walk(pagetable, va0, 0);
    // 물리 주소로 직접 쓰면 사용자 권한 검사를 거치지 않으므로
    // 여기서 쓰기 권한을 확인한다.
    if ((*pte & PTE_W) == 0)
      return -1;

    // 첫 페이지에서는 dstva부터 페이지 끝까지만 한 번에 복사할 수 있다.
    n = PGSIZE - (dstva - va0);
    if (n > len)
      n = len;
    memmove((void *)(pa0 + (dstva - va0)), src, n);

    len -= n;
    src += n;
    dstva = va0 + PGSIZE;
  }
  return 0;
}

// 사용자 주소 srcva에서 커널의 dst로 len바이트를 복사한다.
// 복사 도중 페이지 경계를 만나면 다음 페이지를 다시 찾는다.
// 성공하면 0, 실패하면 -1이다.
int
copyin(pagetable_t pagetable, uint64 psz, char *dst, uint64 srcva, uint64 len)
{
  uint64 n, va0, pa0;

  while (len > 0) {
    va0 = PGROUNDDOWN(srcva);
    pa0 = walkaddr(pagetable, va0);
    if (pa0 == 0) {
      if ((pa0 = vmfault(pagetable, psz, va0, 1)) == 0) {
        return -1;
      }
    }
    n = PGSIZE - (srcva - va0);
    if (n > len)
      n = len;
    memmove(dst, (void *)(pa0 + (srcva - va0)), n);

    len -= n;
    dst += n;
    srcva = va0 + PGSIZE;
  }
  return 0;
}

// 사용자 문자열을 끝의 널 문자까지 커널 버퍼에 복사한다.
// 페이지를 넘더라도 총 max바이트 안에서 널 문자를 찾아야 성공한다.
// 성공하면 0, 주소가 잘못됐거나 문자열 끝을 찾지 못하면 -1을 반환한다.
int
copyinstr(pagetable_t pagetable, uint64 psz, char *dst, uint64 srcva,
          uint64 max)
{
  uint64 n, va0, pa0;
  int got_null = 0;

  while (got_null == 0 && max > 0) {
    va0 = PGROUNDDOWN(srcva);
    pa0 = walkaddr(pagetable, va0);
    if (pa0 == 0) {
      if ((pa0 = vmfault(pagetable, psz, va0, 1)) == 0) {
        return -1;
      }
    }
    n = PGSIZE - (srcva - va0);
    if (n > max)
      n = max;

    char *p = (char *)(pa0 + (srcva - va0));
    while (n > 0) {
      if (*p == '\0') {
        *dst = '\0';
        got_null = 1;
        break;
      } else {
        *dst = *p;
      }
      --n;
      --max;
      p++;
      dst++;
    }

    srcva = va0 + PGSIZE;
  }
  if (got_null) {
    return 0;
  } else {
    return -1;
  }
}

// sbrk가 크기만 늘려 둔 영역에 처음 접근하면 0으로 채운 물리 페이지를 연결한다.
// 주소가 프로세스 크기 밖이거나 이미 매핑돼 있으면
// 지연 할당으로 해결할 수 없다.
// 성공하면 물리 페이지 시작 주소를, 그 밖의 경우에는 0을 반환한다.
uint64
vmfault(pagetable_t pagetable, uint64 psz, uint64 va, int read)
{
  uint64 mem;

  if (va >= psz)
    return 0;
  va = PGROUNDDOWN(va);
  if (ismapped(pagetable, va)) {
    return 0;
  }
  mem = (uint64)kalloc();
  if (mem == 0)
    return 0;
  memset((void *)mem, 0, PGSIZE);
  if (mappages(pagetable, va, PGSIZE, mem, PTE_W | PTE_U | PTE_R) != 0) {
    kfree((void *)mem);
    return 0;
  }
  return mem;
}

// 사용자 접근 권한과 무관하게 유효한 매핑이 있는지만 확인한다.
int
ismapped(pagetable_t pagetable, uint64 va)
{
  pte_t *pte = walk(pagetable, va, 0);
  if (pte == 0) {
    return 0;
  }
  if (*pte & PTE_V) {
    return 1;
  }
  return 0;
}
