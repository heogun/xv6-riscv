#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "defs.h"

void main();
void timerinit();

// entry.S에서 하트별로 사용할 부팅 스택이다.
// 호출 규약에 맞춰 16바이트로 정렬한다.
__attribute__((aligned(16))) char stack0[4096 * NCPU];

// 각 하트는 머신 모드(M 모드)에서 시작해 mret으로
// 슈퍼바이저 모드(S 모드)에 진입한다.
void
start()
{
  // mret이 복원할 권한 수준을 mstatus의 MPP 필드에 지정한다.
  unsigned long x = r_mstatus();
  x &= ~MSTATUS_MPP_MASK;
  x |= MSTATUS_MPP_S;
  w_mstatus(x);

  // mret 이후의 첫 명령어 주소를 main으로 지정한다.
  // 이 주소를 계산하려면 GCC의 -mcmodel=medany 옵션이 필요하다.
  w_mepc((uint64)main);

  // main에서 커널 페이지 테이블을 준비할 때까지 물리 주소를 그대로 쓴다.
  w_satp(0);

  // 위임할 수 있는 예외와 인터럽트를 S 모드로 넘기고
  // 외부·타이머 인터럽트를 허용한다.
  w_medeleg(0xffff);
  w_mideleg(0xffff);
  w_sie(r_sie() | SIE_SEIE | SIE_STIE);

  // 물리 메모리 보호(PMP) 영역을 설정해
  // S 모드에서 물리 메모리 전체에 접근할 수 있게 한다.
  w_pmpaddr0(0x3fffffffffffffull);
  w_pmpcfg0(0xf);

  // 페이지 접근(A)과 쓰기(D) 기록을 하드웨어가 갱신하도록 한다.
  w_menvcfg(r_menvcfg() | MENVCFG_ADUE);

  // 이 하트의 첫 타이머 인터럽트를 예약한다.
  timerinit();

  // cpuid()가 하트 식별자를 바로 읽을 수 있도록 tp에 보관한다.
  int id = r_mhartid();
  w_tp(id);

  // 앞에서 설정한 MPP와 mepc에 따라 S 모드의 main()으로 이동한다.
  asm volatile("mret");
}

// 각 하트가 자신의 타이머를 S 모드에서 직접 설정할 수 있게 한다.
void
timerinit()
{
  // Sstc 확장을 켜서 stimecmp 비교 레지스터를 사용한다.
  w_menvcfg(r_menvcfg() | MENVCFG_STCE);

  // S 모드에서 시간 카운터를 읽을 수 있도록 허용한다.
  w_mcounteren(r_mcounteren() | 2);

  // time이 이 값에 도달하면 첫 인터럽트가 발생한다.
  // 이후 예약은 clockintr()가 맡는다.
  w_stimecmp(r_time() + 1000000);
}
