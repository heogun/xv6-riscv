// 물리 메모리를 4 KiB 페이지 단위로 할당하고 회수한다.
// 사용자 메모리, 커널 스택, 페이지 테이블, 파이프 버퍼가 모두 이 할당기를 쓴다.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

extern char end[]; // kernel.ld가 정한 커널 이미지 바로 다음 주소

// 빈 페이지의 맨 앞에 다음 페이지를 가리키는 포인터를 둔다.
// 페이지를 할당한 뒤에는 호출자가 이 공간까지 덮어써도 된다.
struct run {
  struct run *next;
};

struct {
  struct spinlock lock;
  struct run *freelist;
} kmem;

// 부팅 중 한 번만 실행해 커널이 차지하지 않은 RAM을 빈 목록에 넣는다.
void
kinit()
{
  initlock(&kmem.lock, "kmem");
  freerange(end, (void *)PHYSTOP);
}

// 양쪽 경계에 걸친 불완전한 페이지를 제외하고 온전한 페이지만 반환한다.
void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char *)PGROUNDUP((uint64)pa_start);
  for (; p + PGSIZE <= (char *)pa_end; p += PGSIZE)
    kfree(p);
}

// kalloc()으로 받은 페이지를 빈 목록의 맨 앞에 돌려놓는다.
// 부팅 때는 freerange()가 아직 한 번도 할당하지 않은 페이지를 넘긴다.
void
kfree(void *pa)
{
  struct run *r;

  if (((uint64)pa % PGSIZE) != 0 || (char *)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  // 해제한 메모리를 계속 쓰는 오류가 눈에 띄도록 일정한 값으로 덮는다.
  memset(pa, 1, PGSIZE);

  r = (struct run *)pa;

  acquire(&kmem.lock);
  r->next = kmem.freelist;
  kmem.freelist = r;
  release(&kmem.lock);
}

// 빈 목록에서 첫 페이지를 떼어 커널이 쓸 수 있는 주소를 반환한다.
// 더 이상 남은 페이지가 없으면 0을 반환한다.
void *
kalloc(void)
{
  struct run *r;

  acquire(&kmem.lock);
  r = kmem.freelist;
  if (r)
    kmem.freelist = r->next;
  release(&kmem.lock);

  if (r)
    memset((char *)r, 5, PGSIZE); // 초기화 누락을 찾기 위한 패턴
  return (void *)r;
}
