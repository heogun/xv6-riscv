// 스핀락은 다른 하트가 잠금을 놓을 때까지 반복해서 획득을 시도한다.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "proc.h"
#include "defs.h"

// 공유하기 전에 이름을 지정하고 소유자가 없는 상태로 만든다.
void
initlock(struct spinlock *lk, char *name)
{
  lk->name = name;
  lk->locked = 0;
  lk->cpu = 0;
}

// 잠금을 얻을 때까지 바쁜 대기를 한다. 같은 하트가 중복 획득하면 교착 상태다.
void
acquire(struct spinlock *lk)
{
  push_off(); // 이 하트의 인터럽트 처리기가 같은 잠금을 기다리는 일을 막는다.
  if (holding(lk))
    panic("acquire");

  // locked에 1을 쓰면서 이전 값을 원자적으로 읽는다.
  // 이전 값이 0인 하트만 진입한다.
  // RISC-V에서는 amoswap.w.aq 같은 명령으로 구현된다.
  // acquire 순서는 임계 구역의 읽기와 쓰기가 잠금 획득
  // 앞으로 이동하지 못하게 한다.
  while (__atomic_exchange_n(&lk->locked, 1, __ATOMIC_ACQUIRE) != 0)
    ;

  // holding()에서 현재 하트가 소유자인지 확인할 수 있도록 기록한다.
  lk->cpu = mycpu();
}

// 소유자 정보를 먼저 지우고 다른 하트가 잠금을 획득할 수 있게 한다.
void
release(struct spinlock *lk)
{
  if (!holding(lk))
    panic("release");

  lk->cpu = 0;

  // 0을 원자적으로 저장한다. release 순서는 임계 구역의 메모리 접근이
  // 잠금 해제 뒤로 밀리지 않게 한다.
  // 다음에 잠금을 얻는 하트가 앞선 갱신을 볼 수 있다.
  // RISC-V에서는 저장 명령 앞에 fence rw,w를 두는 방식으로 구현할 수 있다.
  __atomic_store_n(&lk->locked, 0, __ATOMIC_RELEASE);

  pop_off();
}

// 이 하트가 잠금을 보유하는지 검사한다.
// 하트가 바뀌지 않도록 인터럽트가 꺼져 있어야 한다.
int
holding(struct spinlock *lk)
{
  int r;
  r = (lk->locked && lk->cpu == mycpu());
  return r;
}

// push_off()와 pop_off()는 중첩할 수 있다.
// 가장 바깥쪽 호출만 이전 상태를 기억한다.
// 처음부터 인터럽트가 꺼져 있었다면 마지막 pop_off()도 그대로 둔다.

void
push_off(void)
{
  // 인터럽트 허용 비트를 읽으면서 동시에 꺼서 mycpu()
  // 사용 중 강제 문맥 교환을 막는다.
  uint64 flags = rc_sstatus(SSTATUS_SIE);
  int old = !!(flags & SSTATUS_SIE);

  if (mycpu()->noff == 0)
    mycpu()->intena = old;
  mycpu()->noff += 1;
}

// 중첩 깊이를 하나 줄이고 마지막 구간을 벗어날 때만 원래 허용 상태를 복원한다.
void
pop_off(void)
{
  struct cpu *c = mycpu();
  if (intr_get())
    panic("pop_off - interruptible");
  if (c->noff < 1)
    panic("pop_off");
  c->noff -= 1;
  if (c->noff == 0 && c->intena)
    intr_on();
}
