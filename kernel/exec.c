#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "elf.h"

static int loadseg(pde_t *, uint64, struct inode *, uint, uint);

// ELF의 실행·쓰기 권한을 PTE 비트로 바꾼다. 읽기 권한은 uvmalloc()이 추가한다.
int
flags2perm(int flags)
{
  int perm = 0;
  if (flags & 0x1)
    perm = PTE_X;
  if (flags & 0x2)
    perm |= PTE_W;
  return perm;
}

// exec는 프로세스를 유지한 채 프로그램과 주소 공간을 교체한다.
// 실패할 경우 원래 프로그램으로 돌아갈 수 있게 새 페이지 테이블을 따로 만든다.
int
kexec(char *path, char **argv)
{
  char *s, *last;
  int i, off;
  uint64 argc, sz = 0, sp, ustack[MAXARG], stackbase;
  struct elfhdr elf;
  struct inode *ip;
  struct proghdr ph;
  pagetable_t pagetable = 0, oldpagetable;
  struct proc *p = myproc();

  begin_op();

  // 경로에서 실행 파일의 아이노드를 찾아 읽는 동안 잠근다.
  if ((ip = namei(path)) == 0) {
    end_op();
    return -1;
  }
  ilock(ip);

  // 파일 맨 앞에서 ELF 헤더 전체를 읽는다.
  if (readi(ip, 0, (uint64)&elf, 0, sizeof(elf)) != sizeof(elf))
    goto bad;

  // 첫 네 바이트가 ELF 식별자와 일치하는지 확인한다.
  if (elf.magic != ELF_MAGIC)
    goto bad;

  if ((pagetable = proc_pagetable(p)) == 0)
    goto bad;

  // 메모리에 적재할 세그먼트만 골라 새 페이지 테이블에 배치한다.
  for (i = 0, off = elf.phoff; i < elf.phnum; i++, off += sizeof(ph)) {
    if (readi(ip, 0, (uint64)&ph, off, sizeof(ph)) != sizeof(ph))
      goto bad;
    if (ph.type != ELF_PROG_LOAD)
      continue;
    // 파일 내용이 세그먼트에 들어가는지, 끝 주소가 넘치지 않는지,
    // 시작 주소가 정렬됐는지 확인한다.
    if (ph.memsz < ph.filesz)
      goto bad;
    if (ph.vaddr + ph.memsz < ph.vaddr)
      goto bad;
    if (ph.vaddr % PGSIZE != 0)
      goto bad;
    uint64 sz1;
    if ((sz1 = uvmalloc(pagetable, sz, ph.vaddr + ph.memsz,
                        flags2perm(ph.flags))) == 0)
      goto bad;
    sz = sz1;
    // uvmalloc()이 0으로 채웠으므로 파일에 없는 나머지 영역(BSS)은 그대로 둔다.
    if (loadseg(pagetable, ph.vaddr, ip, ph.off, ph.filesz) < 0)
      goto bad;
  }
  iunlockput(ip);
  end_op();
  ip = 0;

  p = myproc();
  uint64 oldsz = p->sz;

  // 페이지 경계부터 보호 페이지 하나와 사용자 스택을 연달아 할당한다.
  // 스택은 높은 주소에서 아래로 자라므로
  // 가장 낮은 페이지의 사용자 접근을 막는다.
  sz = PGROUNDUP(sz);
  uint64 sz1;
  if ((sz1 = uvmalloc(pagetable, sz, sz + (USERSTACK + 1) * PGSIZE, PTE_W)) ==
      0)
    goto bad;
  sz = sz1;
  uvmclear(pagetable, sz - (USERSTACK + 1) * PGSIZE);
  sp = sz;
  stackbase = sp - USERSTACK * PGSIZE;

  // 각 인자 문자열을 새 스택에 복사하고 그 사용자 주소를 ustack에 기록한다.
  for (argc = 0; argv[argc]; argc++) {
    sp -= strlen(argv[argc]) + 1;
    sp -= sp % 16; // 호출 규약에 따라 sp를 16바이트 경계에 맞춘다.
    if (sp < stackbase)
      goto bad;
    if (copyout(pagetable, sz, sp, argv[argc], strlen(argv[argc]) + 1) < 0)
      goto bad;
    ustack[argc] = sp;
  }
  ustack[argc] = 0;

  // 주소 배열과 끝을 표시하는 널 포인터까지 복사한다.
  // 복사한 배열의 시작 주소가 argv다.
  sp -= (argc + 1) * sizeof(uint64);
  sp -= sp % 16;
  if (sp < stackbase)
    goto bad;
  if (copyout(pagetable, sz, sp, (char *)ustack, (argc + 1) * sizeof(uint64)) <
      0)
    goto bad;

  // 새 프로그램의 진입점은 a0에서 argc를, a1에서 argv를 받는다.
  // 시스템 호출의 반환값이 a0에 들어가므로 여기서는 a1만 설정한다.
  p->trapframe->a1 = sp;

  // 디버깅용 이름에는 경로의 마지막 구성 요소만 남긴다.
  for (last = s = path; *s; s++)
    if (*s == '/')
      last = s + 1;
  safestrcpy(p->name, last, sizeof(p->name));

  // 모든 준비가 끝났다. 이제 새 주소 공간을 설치하고
  // 이전 메모리를 해제해도 된다.
  oldpagetable = p->pagetable;
  p->pagetable = pagetable;
  p->sz = sz;
  p->trapframe->epc = elf.entry; // ELF 진입점에서 실행을 시작한다.
  p->trapframe->sp = sp;         // 새 사용자 스택의 시작 위치
  proc_freepagetable(oldpagetable, oldsz);

  return argc; // 시스템 호출 처리기가 a0에 기록할 값

bad:
  // 새로 만든 자원만 회수한다. 파일을 이미 닫았다면 ip는 0이다.
  if (pagetable)
    proc_freepagetable(pagetable, sz);
  if (ip) {
    iunlockput(ip);
    end_op();
  }
  return -1;
}

// 실행 파일의 offset부터 sz바이트를 읽어 가상 주소 va에 적재한다.
// va는 페이지 경계에 맞아야 하며 해당 범위가 미리 매핑돼 있어야 한다.
// 성공하면 0, 파일을 끝까지 읽지 못하면 -1을 반환한다.
static int
loadseg(pagetable_t pagetable, uint64 va, struct inode *ip, uint offset,
        uint sz)
{
  uint i, n;
  uint64 pa;

  for (i = 0; i < sz; i += PGSIZE) {
    pa = walkaddr(pagetable, va + i);
    if (pa == 0)
      panic("loadseg: address should exist");
    if (sz - i < PGSIZE)
      n = sz - i;
    else
      n = PGSIZE;
    if (readi(ip, 0, (uint64)pa, offset + i, n) != n)
      return -1;
  }

  return 0;
}
