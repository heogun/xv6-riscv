// 트랩이 발생한 모드에 따라 진입 경로가 다르다.
// 사용자 모드는 trampoline.S → usertrap(),
// 커널은 kernelvec.S → kerneltrap()을 거친다.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

struct spinlock tickslock;
uint ticks;

extern char trampoline[], uservec[];

// kernelvec.S가 레지스터를 저장한 뒤 kerneltrap()을 호출한다.
void kernelvec();

extern int devintr();

// 모든 하트가 함께 읽는 경과 시간 ticks의 잠금을 초기화한다.
void
trapinit(void)
{
  initlock(&tickslock, "time");
}

// 커널 실행 중 트랩이 발생하면 이 하트의 stvec에 지정한 kernelvec로 진입한다.
void
trapinithart(void)
{
  w_stvec((uint64)kernelvec);
}

// 사용자 모드에서 발생한 시스템 호출, 장치 인터럽트, 예외를 구분해 처리한다.
// 처리를 마치면 trampoline.S가 설치할 사용자 satp 값을 반환한다.
uint64
usertrap(void)
{
  int which_dev = 0;

  if ((r_sstatus() & SSTATUS_SPP) != 0)
    panic("usertrap: not from user mode");

  // 이제 커널에서 실행 중이다. 여기서 발생하는 트랩은 kernelvec가 받아야 한다.
  w_stvec((uint64)kernelvec); //DOC: kernelvec

  struct proc *p = myproc();

  // 다음 트랩이 sepc를 덮어쓰기 전에 사용자 복귀 주소를 보관한다.
  p->trapframe->epc = r_sepc();

  if (r_scause() == 8) {
    // 사용자 모드의 ecall은 예외 번호 8을 발생시킨다.

    if (killed(p))
      kexit(-1);

    // sepc는 ecall 자체를 가리킨다. 같은 호출을 반복하지 않도록
    // 4바이트 길이의 ecall을 건너뛴다.
    p->trapframe->epc += 4;

    // sepc, scause, sstatus에서 필요한 정보를 모두 읽은 뒤에
    // 인터럽트를 허용한다.
    intr_on();

    syscall();
  } else if ((which_dev = devintr()) != 0) {
    // devintr()가 처리했다. 타이머인 경우 아래에서 CPU를 양보한다.
  } else if ((r_scause() == 15 || r_scause() == 13) &&
             vmfault(p->pagetable, p->sz, r_stval(),
                     (r_scause() == 13) ? 1 : 0) != 0) {
    // 읽기(13) 또는 쓰기(15) 폴트를 지연 할당으로 해결했다.
    // epc를 그대로 두어 같은 명령어를 다시 실행한다.
  } else {
    printk("usertrap(): unexpected scause 0x%lx pid=%d\n", r_scause(), p->pid);
    printk("            sepc=0x%lx stval=0x%lx\n", r_sepc(), r_stval());
    setkilled(p);
  }

  if (killed(p))
    kexit(-1);

  // 타이머 틱마다 다른 프로세스에도 실행 기회를 준다.
  if (which_dev == 2)
    yield();

  prepare_return();

  // 복귀 시점에 사용할 사용자 페이지 테이블을 satp 형식으로 만든다.
  uint64 satp = MAKE_SATP(p->pagetable);

  // C 반환값은 a0를 통해 trampoline.S의 userret으로 전달된다.
  return satp;
}

// 이번 사용자 모드 복귀와 다음 커널 진입에 쓸 레지스터를 준비한다.
void
prepare_return(void)
{
  struct proc *p = myproc();

  // stvec를 사용자용 진입점으로 바꾼 뒤 커널에서 인터럽트가 발생하면
  // uservec가 커널 상태를 사용자 상태로 오인한다. 전환 전에 인터럽트를 막는다.
  intr_off();

  // 공통 가상 주소 TRAMPOLINE에 uservec의 오프셋을 더해 진입점을 구한다.
  uint64 trampoline_uservec = TRAMPOLINE + (uservec - trampoline);
  w_stvec(trampoline_uservec);

  // 다음 트랩에서 uservec는 아직 사용자 페이지 테이블을 쓴다.
  // 커널로 넘어가는 데 필요한 값들을 트랩 프레임에서 읽을 수 있게 한다.
  p->trapframe->kernel_satp = r_satp();         // 커널 주소 변환 설정
  p->trapframe->kernel_sp = p->kstack + PGSIZE; // 커널 스택의 위쪽 경계
  p->trapframe->kernel_trap = (uint64)usertrap;
  p->trapframe->kernel_hartid = r_tp(); // cpuid()에 필요한 하트 식별자

  // trampoline.S의 sret이 복원할 권한 수준과 인터럽트 상태를 정한다.

  // 나머지 비트는 유지한다.
  unsigned long x = r_sstatus();
  x &= ~SSTATUS_SPP; // U 모드로 복귀
  x |= SSTATUS_SPIE; // sret이 SPIE를 SIE로 복사
  w_sstatus(x);

  // sret이 이어서 실행할 사용자 명령어의 주소다.
  w_sepc(p->trapframe->epc);
}

// 커널에서 발생한 트랩은 kernelvec를 거쳐 현재 커널 스택에서 처리한다.
void
kerneltrap()
{
  int which_dev = 0;
  uint64 sepc = r_sepc();
  uint64 sstatus = r_sstatus();
  uint64 scause = r_scause();

  if ((sstatus & SSTATUS_SPP) == 0)
    panic("kerneltrap: not from supervisor mode");
  if (intr_get() != 0)
    panic("kerneltrap: interrupts enabled");

  if ((which_dev = devintr()) == 0) {
    // 커널이 처리할 수 없는 트랩이므로 원인과 발생 위치를 출력한다.
    printk("scause=0x%lx sepc=0x%lx stval=0x%lx\n", scause, r_sepc(),
           r_stval());
    panic("kerneltrap");
  }

  // 타이머 인터럽트라도 스케줄러 자체가 실행 중이면 양보할 프로세스가 없다.
  if (which_dev == 2 && myproc() != 0)
    yield();

  // yield()로 다른 프로세스가 실행되는 동안 트랩 레지스터가 바뀔 수 있다.
  // kernelvec의 sret이 중단된 커널 코드로 돌아가도록 원래 값을 복원한다.
  w_sepc(sepc);
  w_sstatus(sstatus);
}

// 모든 하트가 타이머를 받지만 ticks는 0번 하트만 늘린다.
// 그래야 하트 수가 달라져도 pause와 uptime이 세는 시간이 일정하다.
void
clockintr()
{
  if (cpuid() == 0) {
    acquire(&tickslock);
    ticks++;
    wakeup(&ticks);
    release(&tickslock);
  }

  // 비교 시각을 미래로 옮겨 현재 요청을 해제하고 다음 틱을 예약한다.
  // QEMU virt의 시간 카운터에서 1,000,000은 약 0.1초다.
  w_stimecmp(r_time() + 1000000);
}

// scause의 최상위 비트와 원인 번호로 인터럽트를 구분한다.
// 타이머면 2, 외부 장치면 1, 여기서 처리하지 못한 트랩이면 0을 반환한다.
int
devintr()
{
  uint64 scause = r_scause();

  if (scause == 0x8000000000000009L) {
    // PLIC를 통해 전달된 S 모드 외부 인터럽트다.

    // 처리할 요청 하나를 가져온다. irq가 0이면 현재 맡을 요청이 없다.
    int irq = plic_claim();

    if (irq == UART0_IRQ) {
      uartintr();
    } else if (irq == VIRTIO0_IRQ) {
      virtio_disk_intr();
    } else if (irq) {
      printk("unexpected interrupt irq=%d\n", irq);
    }

    // 처리가 끝났음을 알려야 PLIC가 같은 장치의 다음 요청을 전달할 수 있다.
    if (irq)
      plic_complete(irq);

    return 1;
  } else if (scause == 0x8000000000000005L) {
    // S 모드 타이머 인터럽트는 PLIC를 거치지 않는다.
    clockintr();
    return 2;
  } else {
    return 0;
  }
}
