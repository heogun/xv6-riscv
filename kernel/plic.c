#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "defs.h"

// 플랫폼 인터럽트 제어기(PLIC)가 외부 장치의 요청을 각 하트로 전달한다.

// 장치별 우선순위는 모든 하트가 공유하므로 한 번만 설정한다.
void
plicinit(void)
{
  // 우선순위 0은 비활성 상태다. 사용할 장치에는 0보다 큰 값을 준다.
  *(volatile uint32 *)(PLIC + UART0_IRQ * 4) = 1;
  *(volatile uint32 *)(PLIC + VIRTIO0_IRQ * 4) = 1;
}

// 현재 하트의 S 모드로 전달할 장치와 우선순위 기준을 설정한다.
void
plicinithart(void)
{
  int hart = cpuid();

  // UART와 VirtIO 디스크의 인터럽트 번호에 해당하는 비트를 켠다.
  *(volatile uint32 *)PLIC_SENABLE(hart) =
    (1 << UART0_IRQ) | (1 << VIRTIO0_IRQ);

  // 임계값을 0으로 두어 우선순위가 양수인 요청을 받는다.
  *(volatile uint32 *)PLIC_SPRIORITY(hart) = 0;
}

// 처리할 인터럽트 번호를 PLIC에서 가져온다. 대기 중인 요청이 없으면 0이다.
int
plic_claim(void)
{
  int hart = cpuid();
  int irq = *(volatile uint32 *)PLIC_SCLAIM(hart);
  return irq;
}

// 처리한 IRQ 번호를 같은 레지스터에 써서 완료를 알린다.
void
plic_complete(int irq)
{
  int hart = cpuid();
  *(volatile uint32 *)PLIC_SCLAIM(hart) = irq;
}
