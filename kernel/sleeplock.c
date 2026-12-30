// 슬립락을 기다리는 프로세스는 CPU를 양보한다.
// 내부 스핀락은 상태를 확인하고 바꿀 때만 잡는다.

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "sleeplock.h"

// 내부 스핀락을 초기화하고 슬립락을 비워 둔다.
void
initsleeplock(struct sleeplock *lk, char *name)
{
  initlock(&lk->lk, "sleep lock");
  lk->name = name;
  lk->locked = 0;
  lk->pid = 0;
}

// 깨어난 뒤 다른 프로세스가 먼저 획득했을 수 있으므로
// while로 조건을 다시 확인한다.
void
acquiresleep(struct sleeplock *lk)
{
  acquire(&lk->lk);
  while (lk->locked) {
    // 깨우기를 놓치지 않도록 채널을 먼저 등록하고, 잠들기 전에 스핀락을 놓는다.
    sleep_prepare(lk);
    release(&lk->lk);
    sleep();
    acquire(&lk->lk);
  }
  lk->locked = 1;
  lk->pid = myproc()->pid;
  release(&lk->lk);
}

// 소유자를 지우고 이 잠금의 주소를 대기 채널로 쓴 프로세스를 모두 깨운다.
void
releasesleep(struct sleeplock *lk)
{
  acquire(&lk->lk);
  lk->locked = 0;
  lk->pid = 0;
  wakeup(lk);
  release(&lk->lk);
}

// 잠금 상태와 소유자 PID를 같은 임계 구역에서 읽는다.
int
holdingsleep(struct sleeplock *lk)
{
  int r;

  acquire(&lk->lk);
  r = lk->locked && (lk->pid == myproc()->pid);
  release(&lk->lk);
  return r;
}
