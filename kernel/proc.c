// 프로세스 생성과 종료, 하트별 스케줄링, 대기와 깨우기를 관리한다.
// 프로세스의 커널 문맥은 p->context에,
// 사용자 레지스터는 p->trapframe에 저장한다.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

struct cpu cpus[NCPU];

struct proc proc[NPROC];

struct proc *initproc;

int nextpid = 1;
struct spinlock pid_lock;

extern void forkret(void);
static void freeproc(struct proc *p);

extern char trampoline[]; // trampoline.S

// wait_lock은 부모 관계의 변경과 wait의 자식 검사를 직렬화한다.
// 부모가 기다리기로 결정하는 사이 자식의 종료 알림을 놓치지 않게 한다.
// 잠금 순서는 항상 wait_lock이 먼저이고 개별 p->lock이 나중이다.
struct spinlock wait_lock;

// 프로세스 테이블의 각 칸에 커널 스택 한 페이지를 미리 할당한다.
// KSTACK이 스택 사이에 비워 둔 페이지로 넘어가면 페이지 폴트가 발생한다.
void
proc_mapstacks(pagetable_t kpgtbl)
{
  struct proc *p;

  for (p = proc; p < &proc[NPROC]; p++) {
    char *pa = kalloc();
    if (pa == 0)
      panic("kalloc");
    uint64 va = KSTACK((int)(p - proc));
    kvmmap(kpgtbl, va, (uint64)pa, PGSIZE, PTE_R | PTE_W);
  }
}

// 각 칸의 잠금과 스택 주소를 준비한다. UNUSED인 칸만 할당할 수 있다.
void
procinit(void)
{
  struct proc *p;

  initlock(&pid_lock, "nextpid");
  initlock(&wait_lock, "wait_lock");
  for (p = proc; p < &proc[NPROC]; p++) {
    initlock(&p->lock, "proc");
    p->state = UNUSED;
    p->kstack = KSTACK((int)(p - proc));
  }
}

// 하트 식별자를 읽어 사용하는 동안 다른 하트로 옮겨 가지 않도록
// 인터럽트를 끈 상태에서 호출한다.
int
cpuid()
{
  int id = r_tp();
  return id;
}

// 현재 하트의 cpu 구조체를 찾는다.
// 이 포인터를 사용하는 동안에는 인터럽트를 꺼 둔다.
struct cpu *
mycpu(void)
{
  int id = cpuid();
  struct cpu *c = &cpus[id];
  return c;
}

// 현재 실행 중인 프로세스를 찾는다.
// 스케줄러처럼 실행 주체가 없을 때는 0을 반환한다.
struct proc *
myproc(void)
{
  push_off();
  struct cpu *c = mycpu();
  struct proc *p = c->proc;
  pop_off();
  return p;
}

// 여러 하트가 동시에 fork해도 같은 PID를 받지 않도록
// 읽기와 증가를 함께 보호한다.
int
allocpid()
{
  int pid;

  acquire(&pid_lock);
  pid = nextpid;
  nextpid = nextpid + 1;
  release(&pid_lock);

  return pid;
}

// 빈 칸을 찾아 커널에서 실행할 최소한의 자원을 준비한다.
// 성공하면 호출자가 초기화를 마칠 수 있도록 p->lock을 잡은 채 반환한다.
// 빈 칸이나 메모리가 부족하면 0을 반환한다.
static struct proc *
allocproc(void)
{
  struct proc *p;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == UNUSED) {
      goto found;
    } else {
      release(&p->lock);
    }
  }
  return 0;

found:
  p->pid = allocpid();
  p->state = USED;

  // 트랩 진입과 복귀에 쓸 레지스터 저장 공간을 한 페이지 확보한다.
  if ((p->trapframe = (struct trapframe *)kalloc()) == 0) {
    freeproc(p);
    release(&p->lock);
    return 0;
  }

  // 아직 사용자 프로그램이 없는 페이지 테이블을 만든다.
  p->pagetable = proc_pagetable(p);
  if (p->pagetable == 0) {
    freeproc(p);
    release(&p->lock);
    return 0;
  }

  // 새 프로세스에는 중단됐던 호출 지점이 없다. 첫 swtch의 ret이
  // 빈 커널 스택에서 forkret으로 향하도록 복귀 주소와 sp를 미리 채운다.
  memset(&p->context, 0, sizeof(p->context));
  p->context.ra = (uint64)forkret;
  p->context.sp = p->kstack + PGSIZE;

  return p;
}

// p->lock을 잡은 상태에서 프로세스 전용 메모리를 회수하고 칸을 비운다.
// 부팅 때 이 칸에 배정한 커널 스택은 다음 프로세스가 다시 쓴다.
static void
freeproc(struct proc *p)
{
  if (p->trapframe)
    kfree((void *)p->trapframe);
  p->trapframe = 0;
  if (p->pagetable)
    proc_freepagetable(p->pagetable, p->sz);
  p->pagetable = 0;
  p->sz = 0;
  p->pid = 0;
  p->name[0] = 0;
  p->chan = 0;
  p->killed = 0;
  p->xstate = 0;
  p->state = UNUSED;
}

// 새 사용자 페이지 테이블에 트램펄린과 트랩 프레임 매핑만 준비한다.
pagetable_t
proc_pagetable(struct proc *p)
{
  pagetable_t pagetable;

  // 루트 테이블을 먼저 확보한다.
  pagetable = uvmcreate();
  if (pagetable == 0)
    return 0;

  // 가장 높은 페이지에는 모든 프로세스가 공유하는 트랩 진입·복귀 코드를 둔다.
  // S 모드에서만 실행해야 하므로 PTE_U를 주지 않는다.
  if (mappages(pagetable, TRAMPOLINE, PGSIZE, (uint64)trampoline,
               PTE_R | PTE_X) < 0) {
    uvmfree(pagetable, 0);
    return 0;
  }

  // 바로 아래에는 이 프로세스 전용의 트랩 프레임을 읽고 쓸 수 있게 매핑한다.
  if (mappages(pagetable, TRAPFRAME, PGSIZE, (uint64)(p->trapframe),
               PTE_R | PTE_W) < 0) {
    uvmunmap(pagetable, TRAMPOLINE, 1, 0);
    uvmfree(pagetable, 0);
    return 0;
  }

  return pagetable;
}

// 특수 페이지 두 개는 매핑만 제거한다. 트램펄린은 공용이고
// 트랩 프레임은 freeproc()이 회수한다.
// 그 뒤 실제 사용자 메모리와 페이지 테이블을 해제한다.
void
proc_freepagetable(pagetable_t pagetable, uint64 sz)
{
  uvmunmap(pagetable, TRAMPOLINE, 1, 0);
  uvmunmap(pagetable, TRAPFRAME, 1, 0);
  uvmfree(pagetable, sz);
}

// 첫 프로세스가 실행 가능하도록 준비한다.
// /init은 이 프로세스가 처음 실행될 때 적재한다.
void
userinit(void)
{
  struct proc *p;

  p = allocproc();
  initproc = p;

  p->cwd = namei("/");

  p->state = RUNNABLE;

  release(&p->lock);
}

// 사용자 메모리를 n바이트 늘리거나 줄인다. 성공하면 0, 실패하면 -1을 반환한다.
int
growproc(int n)
{
  uint64 sz;
  struct proc *p = myproc();

  sz = p->sz;
  if (n > 0) {
    if (sz + n > TRAPFRAME) {
      return -1;
    }
    if ((sz = uvmalloc(p->pagetable, sz, sz + n, PTE_W)) == 0) {
      return -1;
    }
  } else if (n < 0) {
    sz = uvmdealloc(p->pagetable, sz, sz + n);
  }
  p->sz = sz;
  return 0;
}

// 부모의 실행 상태를 복사해 자식을 만든다. 두 프로세스는 같은 사용자 명령어에서
// 실행을 이어 가지만 fork의 반환값으로 자신이 어느 쪽인지 구별한다.
int
kfork(void)
{
  int i, pid;
  struct proc *np;
  struct proc *p = myproc();

  // 자식의 초기화가 끝날 때까지 np->lock을 유지한다.
  if ((np = allocproc()) == 0) {
    return -1;
  }

  // 부모가 사용 중인 메모리를 자식의 새 물리 페이지에 복사한다.
  if (uvmcopy(p->pagetable, np->pagetable, p->sz) < 0) {
    freeproc(np);
    release(&np->lock);
    return -1;
  }
  np->sz = p->sz;

  // ecall 다음 명령어의 주소와 사용자 레지스터를 그대로 물려준다.
  *(np->trapframe) = *(p->trapframe);

  // 부모는 자식 PID를 반환받지만 자식의 a0에는 0이 들어간다.
  np->trapframe->a0 = 0;

  // 같은 열린 파일을 참조하므로 부모와 자식은 파일 오프셋도 공유한다.
  for (i = 0; i < NOFILE; i++)
    if (p->ofile[i])
      np->ofile[i] = filedup(p->ofile[i]);
  np->cwd = idup(p->cwd);

  safestrcpy(np->name, p->name, sizeof(p->name));

  pid = np->pid;

  // wait_lock을 먼저 잡아야 하므로 자식 잠금을 풀어 둔다.
  // 아직 RUNNABLE 상태가 아니어서 스케줄러가 자식을 실행할 수 없다.
  release(&np->lock);

  acquire(&wait_lock);
  np->parent = p;
  release(&wait_lock);

  acquire(&np->lock);
  np->state = RUNNABLE;
  release(&np->lock);

  return pid;
}

// 종료하는 프로세스의 자식을 init에 맡긴다.
// 호출자는 wait_lock을 잡고 있어야 한다.
// 이미 종료한 자식이 있을 수 있어 새 부모인 init도 깨운다.
void
reparent(struct proc *p)
{
  struct proc *pp;

  for (pp = proc; pp < &proc[NPROC]; pp++) {
    if (pp->parent == p) {
      pp->parent = initproc;
      wakeup(initproc);
    }
  }
}

// 현재 프로세스의 실행을 끝낸다. 부모가 wait로 종료 상태를 가져갈 때까지
// 프로세스 테이블의 칸과 메모리를 ZOMBIE 상태로 남겨 둔다.
void
kexit(int status)
{
  struct proc *p = myproc();

  if (p == initproc)
    panic("init exiting");

  // 열린 파일마다 이 프로세스가 보유한 참조를 하나씩 놓는다.
  for (int fd = 0; fd < NOFILE; fd++) {
    if (p->ofile[fd]) {
      struct file *f = p->ofile[fd];
      fileclose(f);
      p->ofile[fd] = 0;
    }
  }

  // 현재 디렉터리의 마지막 참조라면 디스크 갱신이 필요할 수 있다.
  begin_op();
  iput(p->cwd);
  end_op();
  p->cwd = 0;

  acquire(&wait_lock);

  // 남은 자식의 부모를 init으로 바꾼다.
  reparent(p);

  // 부모를 먼저 깨워도 wait_lock을 풀 때까지는 자식 상태를 확인할 수 없다.
  // 그때는 이미 아래에서 ZOMBIE로 바꾼 뒤다.
  wakeup(p->parent);

  acquire(&p->lock);

  p->xstate = status;
  p->state = ZOMBIE;

  release(&wait_lock);

  // 스케줄러가 문맥 교환을 마치고 p->lock을 놓으면
  // 부모가 이 칸을 회수할 수 있다.
  sched();
  panic("zombie exit");
}

// 종료한 자식 하나의 상태를 수집하고 PID를 반환한다.
// 자식이 없거나 대기가 중단되거나 상태 복사에 실패하면 -1을 반환한다.
int
kwait(uint64 addr)
{
  struct proc *pp;
  int havekids, pid;
  struct proc *p = myproc();

  acquire(&wait_lock);

  for (;;) {
    // 부모 관계가 바뀌지 않는 동안 자식들 중 ZOMBIE를 찾는다.
    havekids = 0;
    for (pp = proc; pp < &proc[NPROC]; pp++) {
      if (pp->parent == p) {
        // 자식이 커널 스택을 다 쓰고 스케줄러로
        // 넘어갈 때까지 잠금에서 기다린다.
        acquire(&pp->lock);

        havekids = 1;
        if (pp->state == ZOMBIE) {
          // 상태를 사용자 공간에 전달한 뒤에만 이 칸을 비운다.
          pid = pp->pid;
          if (addr != 0 &&
              copyout(p->pagetable, p->sz, addr, (char *)&pp->xstate,
                      sizeof(pp->xstate)) < 0) {
            release(&pp->lock);
            release(&wait_lock);
            return -1;
          }
          pp->parent = 0;
          freeproc(pp);
          release(&pp->lock);
          release(&wait_lock);
          return pid;
        }
        release(&pp->lock);
      }
    }

    // 기다릴 자식이 없거나 부모 자신이 종료 요청을 받았다면 대기를 끝낸다.
    if (!havekids || killed(p)) {
      release(&wait_lock);
      return -1;
    }

    // wait_lock을 놓기 전에 대기 채널을 등록해 자식의
    // 종료 알림이 유실되지 않게 한다.
    sleep_prepare(p); //DOC: wait-sleep
    release(&wait_lock);
    sleep();
    acquire(&wait_lock);
  }
}

// 각 하트의 스케줄러는 프로세스 테이블을 반복해서 순회한다.
// RUNNABLE인 프로세스를 고르면 swtch로 그 커널 문맥에 진입한다.
// 프로세스가 sched()를 부르면 이곳의 swtch 다음 줄에서 실행이 재개된다.
void
scheduler(void)
{
  struct proc *p;
  struct cpu *c = mycpu();

  c->proc = 0;
  for (;;) {
    // 직전 프로세스가 인터럽트를 막았다면 여기서 밀린 요청을 처리한다.
    // 이후에는 다시 인터럽트를 끄고 실행할 프로세스를 찾는다.
    // 마지막 검사와 wfi 사이에 인터럽트를 먼저 처리해 버리면
    // 실행할 프로세스가 생겼는데도 하트가 잠들 수 있다.
    intr_on();
    intr_off();

    int found = 0;
    for (p = proc; p < &proc[NPROC]; p++) {
      acquire(&p->lock);
      if (p->state == RUNNABLE) {
        // p->lock을 잡은 채 문맥을 넘긴다. 프로세스 쪽에서 이 잠금을 풀고,
        // 나중에 스케줄러로 돌아오기 전에 다시 잡는다.
        p->state = RUNNING;
        c->proc = p;
        swtch(&c->context, &p->context);

        // 아래 release가 인터럽트를 다시 켜지 않도록 한다.
        mycpu()->intena = 0;

        // 프로세스가 실행을 멈추고 돌아왔다. 이미 RUNNING을 벗어난 상태다.
        c->proc = 0;
        found = 1;
      }
      release(&p->lock);
    }
    if (found == 0) {
      // 실행할 프로세스가 없으면 인터럽트가 올 때까지 이 하트를 대기시킨다.
      asm volatile("wfi");
    }
  }
}

// 프로세스에서 이 하트의 스케줄러로 제어를 넘긴다.
// 호출자는 RUNNING을 벗어난 상태로 바꾸고 p->lock만 잡고 있어야 한다.
// 다른 하트에서 재개될 수 있으므로 이 커널 스레드의 인터럽트 허용 상태를
// 스택에 따로 저장했다가 재개된 하트의 cpu 구조체에 복원한다.
void
sched(void)
{
  int intena;
  struct proc *p = myproc();

  if (!holding(&p->lock))
    panic("sched p->lock");
  if (mycpu()->noff != 1)
    panic("sched locks");
  if (p->state == RUNNING)
    panic("sched RUNNING");
  if (intr_get())
    panic("sched interruptible");

  intena = mycpu()->intena;
  swtch(&p->context, &mycpu()->context);
  mycpu()->intena = intena;
}

// 다시 실행될 자격은 유지한 채 CPU를 양보한다.
void
yield(void)
{
  struct proc *p = myproc();
  acquire(&p->lock);
  p->state = RUNNABLE;
  sched();
  release(&p->lock);
}

// 처음 선택된 프로세스는 allocproc()이 설정한 복귀 주소를 통해 여기서 시작한다.
void
forkret(void)
{
  extern char userret[];
  static int first = 1;
  struct proc *p = myproc();

  // 스케줄러가 잡은 채로 넘긴 잠금을 프로세스 쪽에서 해제한다.
  release(&p->lock);

  if (first) {
    first = 0;

    // 파일 시스템 초기화 중 디스크 응답을 기다리며 sleep할 수 있다.
    // 그래서 main 대신 첫 프로세스의 커널 문맥에서 한 번만 실행한다.
    fsinit(ROOTDEV);

    // 이제 파일을 읽을 수 있다. /init을 적재하고 첫 인자 argc를 a0에 넣는다.
    p->trapframe->a0 = kexec("/init", (char *[]){"/init", 0});
    if (p->trapframe->a0 == -1) {
      panic("exec");
    }
  }

  // 일반적인 usertrap()의 반환 경로와 같은 방식으로 사용자 모드에 들어간다.
  prepare_return();
  uint64 satp = MAKE_SATP(p->pagetable);
  uint64 trampoline_userret = TRAMPOLINE + (userret - trampoline);
  ((void (*)(uint64))trampoline_userret)(satp);
}

// 조건을 보호하는 잠금을 놓기 전에 대기 채널을 등록한다.
// 등록만 마쳤을 뿐 아직 실행 중이므로 그 사이에 wakeup()이 올 수 있다.
void
sleep_prepare(void *chan)
{
  struct proc *p = myproc();

  acquire(&p->lock);
  if (chan == 0)
    panic("sleep_prepare: zero chan");
  p->chan = chan;
  release(&p->lock);
}

// sleep_prepare() 뒤 조건 잠금을 놓고 호출한다. 채널이 남아 있을 때만 잠든다.
// 이미 wakeup()이 채널을 지웠다면 잠들지 않고 바로 돌아간다.
// 호출자는 조건 잠금을 다시 획득하고 기다리던 조건을 재검사해야 한다.
void
sleep(void)
{
  struct proc *p = myproc();

  acquire(&p->lock);
  if (p->chan != 0) {
    p->state = SLEEPING;
    sched();
  }
  release(&p->lock);
}

// 같은 채널에 등록한 프로세스를 모두 깨운다.
// 어느 프로세스가 먼저 실행될지는 스케줄러가 정한다.
void
wakeup(void *chan)
{
  struct proc *p;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->chan == chan) {
      // 대기 등록을 지워 아직 sleep()에 들어가지 않은
      // 프로세스에도 알림을 남긴다.
      p->chan = 0;

      // 이미 잠든 프로세스는 스케줄러가 다시 고를 수 있도록 RUNNABLE로 바꾼다.
      if (p->state == SLEEPING) {
        p->state = RUNNABLE;
      }
    }
    release(&p->lock);
  }
}

// PID로 프로세스를 찾아 종료를 요청한다. 대상이 안전한 지점에서 직접 종료한다.
// 예를 들어 usertrap()은 사용자 모드 복귀 전에 이 표시를 검사한다.
int
kkill(int pid)
{
  struct proc *p;

  if (pid == 0)
    return -1;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->pid == pid) {
      p->killed = 1;
      if (p->state == SLEEPING) {
        // 잠든 프로세스도 실행을 재개해 종료 요청을 확인할 수 있게 한다.
        p->state = RUNNABLE;
      }
      release(&p->lock);
      return 0;
    }
    release(&p->lock);
  }
  return -1;
}

// 프로세스 잠금 아래 종료 요청을 기록한다.
void
setkilled(struct proc *p)
{
  acquire(&p->lock);
  p->killed = 1;
  release(&p->lock);
}

// 다른 하트가 갱신할 수 있는 종료 요청을 잠금 아래 읽는다.
int
killed(struct proc *p)
{
  int k;

  acquire(&p->lock);
  k = p->killed;
  release(&p->lock);
  return k;
}

// user_dst에 따라 목적지를 사용자 주소 또는 커널 주소로 해석한다.
// 사용자 주소는 페이지 테이블을 거쳐야 한다.
// 성공하면 0, 실패하면 -1을 반환한다.
int
either_copyout(int user_dst, uint64 dst, void *src, uint64 len)
{
  struct proc *p = myproc();
  if (user_dst) {
    return copyout(p->pagetable, p->sz, dst, src, len);
  } else {
    memmove((char *)dst, src, len);
    return 0;
  }
}

// user_src에 따라 사용자 공간 또는 커널 공간에서 커널 버퍼로 복사한다.
// 성공하면 0, 실패하면 -1을 반환한다.
int
either_copyin(void *dst, int user_src, uint64 src, uint64 len)
{
  struct proc *p = myproc();
  if (user_src) {
    return copyin(p->pagetable, p->sz, dst, src, len);
  } else {
    memmove(dst, (char *)src, len);
    return 0;
  }
}

// 콘솔에서 Ctrl-P를 누르면 프로세스 목록을 출력한다.
// 잠금 때문에 멈춘 시스템도 진단할 수 있도록 잠금을 잡지 않는다.
// 따라서 목록을 출력하는 도중에도 상태가 바뀔 수 있다.
void
procdump(void)
{
  static char *states[] = {
    // clang-format off
    [UNUSED]    = "unused",
    [USED]      = "used",
    [SLEEPING]  = "sleep ",
    [RUNNABLE]  = "runble",
    [RUNNING]   = "run   ",
    [ZOMBIE]    = "zombie"
    // clang-format on
  };
  struct proc *p;
  char *state;

  printk("\n");
  for (p = proc; p < &proc[NPROC]; p++) {
    if (p->state == UNUSED)
      continue;
    if (p->state >= 0 && p->state < NELEM(states) && states[p->state])
      state = states[p->state];
    else
      state = "???";
    printk("%d %s %s", p->pid, state, p->name);
    printk("\n");
  }
}
