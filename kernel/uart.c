// 16550A 계열 UART 드라이버다. 일반 쓰기는 인터럽트로,
// 커널의 동기 출력은 폴링으로 처리한다.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "proc.h"
#include "defs.h"

// UART0을 기준으로 바이트 오프셋을 더해 메모리에 매핑된 장치 레지스터를 찾는다.
#define Reg(reg) ((volatile unsigned char *)(UART0 + (reg)))

#define ReadReg(reg)     (*(Reg(reg)))
#define WriteReg(reg, v) (*(Reg(reg)) = (v))

// 같은 오프셋이라도 읽기와 쓰기에 따라 레지스터의 의미가 다를 수 있다.
// 16550 레지스터 설명은 http://byterunner.com/16550.html 참조.
#define RHR             0        // 수신 바이트 읽기
#define THR             0        // 송신 바이트 쓰기
#define IER             1        // 인터럽트 허용
#define IER_RX_ENABLE   (1 << 0) // 수신 인터럽트
#define IER_TX_ENABLE   (1 << 1) // 송신 인터럽트
#define FCR             2        // FIFO 제어
#define FCR_FIFO_ENABLE (1 << 0)
#define FCR_FIFO_CLEAR  (3 << 1) // 송수신 FIFO 비우기
#define ISR             2        // 인터럽트 상태
#define LCR             3        // 통신 형식 설정
#define LCR_EIGHT_BITS  (3 << 0)
#define LCR_BAUD_LATCH  (1 << 7) // 전송 속도 설정 모드
#define LSR             5        // 송수신 상태
#define LSR_RX_READY    (1 << 0) // RHR에서 읽을 문자가 있음
#define LSR_TX_IDLE     (1 << 5) // THR에 다음 문자를 쓸 수 있음

// 송신 상태와 대기 채널은 tx_lock으로 보호한다.
static struct spinlock tx_lock;
static int tx_busy; // 송신기가 사용 중인가
static int tx_chan; // 이 변수의 주소가 송신 대기 채널이다.

extern volatile int panicking; // panic 메시지를 출력하는 중
extern volatile int panicked;  // panic 출력까지 끝난 상태

// 전송 속도와 문자 형식을 정한 뒤 송수신 인터럽트를 켠다.
void
uartinit(void)
{
  // 설정을 바꾸는 동안 UART 인터럽트를 막는다.
  WriteReg(IER, 0x00);

  // 전송 속도 분주 값을 쓸 수 있도록 레지스터의 용도를 바꾼다.
  WriteReg(LCR, LCR_BAUD_LATCH);

  // 38.4 kbaud에 해당하는 분주 값의 하위 바이트
  WriteReg(0, 0x03);

  // 같은 값의 상위 바이트
  WriteReg(1, 0x00);

  // 속도 설정 모드를 끝내고 데이터 8비트, 패리티 없음으로 설정한다.
  WriteReg(LCR, LCR_EIGHT_BITS);

  // 송수신 FIFO를 비우고 활성화한다.
  WriteReg(FCR, FCR_FIFO_ENABLE | FCR_FIFO_CLEAR);

  // 송신과 수신 양쪽의 인터럽트를 허용한다.
  WriteReg(IER, IER_TX_ENABLE | IER_RX_ENABLE);

  initlock(&tx_lock, "uart");
}

// write 호출을 처리하는 프로세스가 buf의 문자를 차례로 보낸다.
// 송신기가 바쁠 때 잠들 수 있으므로 인터럽트 처리기에서는 호출할 수 없다.
void
uartwrite(char buf[], int n)
{
  acquire(&tx_lock);

  int i = 0;
  while (i < n) {
    while (tx_busy != 0) {
      // uartintr()이 tx_busy를 0으로 바꾸고 깨울 때까지 기다린다.
      sleep_prepare(&tx_chan);
      release(&tx_lock);
      sleep();
      acquire(&tx_lock);
    }
    WriteReg(THR, buf[i]);
    i += 1;
    tx_busy = 1;
  }

  release(&tx_lock);
}

// printk와 입력 에코에 쓰는 동기 출력이다. 인터럽트를 기다리며 잠들 수 없는
// 상황에서도 동작하도록 상태 레지스터를 반복해 읽는다.
void
uartputc_sync(int c)
{
  if (panicking == 0)
    push_off();

  if (panicked) {
    for (;;)
      ;
  }

  // 송신 레지스터가 비어 다음 문자를 받을 수 있을 때까지 기다린다.
  while ((ReadReg(LSR) & LSR_TX_IDLE) == 0)
    ;
  WriteReg(THR, c);

  if (panicking == 0)
    pop_off();
}

// 수신 바이트 하나를 반환한다. 아직 도착한 데이터가 없으면 -1을 반환한다.
static int
uartgetc(void)
{
  // 수신 레지스터를 읽기 전에 준비 비트를 확인한다.
  if (ReadReg(LSR) & LSR_RX_READY) {
    return ReadReg(RHR);
  } else {
    return -1;
  }
}

// devintr()에서 호출한다. 한 인터럽트에 송신 가능과
// 수신 완료가 함께 표시될 수 있다.
void
uartintr(void)
{
  ReadReg(ISR); // 인터럽트 수신 확인

  acquire(&tx_lock);
  if (ReadReg(LSR) & LSR_TX_IDLE) {
    // 다음 문자를 보낼 수 있으므로 송신 대기 중인 프로세스를 깨운다.
    tx_busy = 0;
    wakeup(&tx_chan);
  }
  release(&tx_lock);

  // 현재 수신 FIFO에 쌓인 문자를 모두 꺼내 콘솔로 보낸다.
  while (1) {
    int c = uartgetc();
    if (c == -1)
      break;
    consoleintr(c);
  }
}
