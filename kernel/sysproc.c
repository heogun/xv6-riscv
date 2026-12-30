// 프로세스와 시간 관련 시스템 호출의 인자를 해석하고 커널 내부 함수에 전달한다.

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"

// 종료 상태를 부모에게 남기고 현재 프로세스의 실행을 끝낸다.
uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0; // kexit()은 돌아오지 않는다.
}

// 호출한 프로세스 자신의 식별자를 반환한다.
uint64
sys_getpid(void)
{
  return myproc()->pid;
}

// 자식의 반환값은 kfork()가 자식 트랩 프레임에 따로 쓴다.
uint64
sys_fork(void)
{
  return kfork();
}

// 종료 상태를 받을 사용자 주소를 전달한다. 주소가 0이면 상태는 버린다.
uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

// 힙 크기를 n바이트만큼 바꾸고 변경 전 끝 주소를 반환한다.
uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  // 축소 요청은 할당 방식과 관계없이 즉시 처리해 불필요한 페이지를 돌려준다.
  if (t == SBRK_EAGER || n < 0) {
    if (growproc(n) < 0) {
      return -1;
    }
  } else {
    // 지연 할당은 주소 범위만 늘린다.
    // 처음 접근할 때 vmfault()가 물리 페이지를 붙인다.
    // 끝 주소의 덧셈이 넘치거나 트랩 프레임을 침범하는 요청은 거부한다.
    if (addr + n < addr)
      return -1;
    if (addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

// 시작 시점부터 n틱이 지날 때까지 기다린다.
// 깨어날 때마다 경과 시간을 다시 확인한다.
uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if (n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while (ticks - ticks0 < n) {
    if (killed(myproc())) {
      release(&tickslock);
      return -1;
    }
    // 잠금을 놓기 전에 대기 채널을 등록해야 그 사이에 온 틱을 놓치지 않는다.
    sleep_prepare(&ticks);
    release(&tickslock);
    sleep();
    acquire(&tickslock);
  }
  release(&tickslock);
  return 0;
}

// 지정한 프로세스에 종료를 요청한다. 실제 종료는 대상 프로세스가 처리한다.
uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// 부팅 이후 0번 하트가 센 타이머 틱 수를 잠금으로 보호해 읽는다.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}
