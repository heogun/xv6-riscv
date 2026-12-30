// 콘솔은 UART가 한 글자씩 받은 입력을 줄 단위로 모아 read에 전달한다.
// Enter는 줄을 확정하고 Ctrl-H는 한 글자, Ctrl-U는 편집 중인 줄을 지운다.
// Ctrl-D는 입력 끝을 알리고 Ctrl-P는 프로세스 목록을 출력한다.

#include <stdarg.h>

#include "types.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"
#include "memlayout.h"
#include "riscv.h"
#include "defs.h"
#include "proc.h"

#define BACKSPACE 0x100       // 일반 바이트와 구분하는 화면 지우기 요청
#define C(x)      ((x) - '@') // 대문자에 대응하는 제어 문자

// 인터럽트나 sleep에 의존하지 않고 한 글자를 보낸다.
// 인터럽트 처리 중 입력을 화면에 되비추거나 printk가 출력할 때도 쓸 수 있다.
void
consputc(int c)
{
  if (c == BACKSPACE) {
    // 커서를 왼쪽으로 옮기고 공백으로 덮은 뒤 커서를 다시 왼쪽으로 옮긴다.
    uartputc_sync('\b');
    uartputc_sync(' ');
    uartputc_sync('\b');
  } else {
    uartputc_sync(c);
  }
}

struct {
  struct spinlock lock;

  // 원형 입력 버퍼에서 [r, w)는 읽을 수 있는 구간이고
  // [w, e)는 아직 편집 중인 구간이다.
#define INPUT_BUF_SIZE 128
  char buf[INPUT_BUF_SIZE];
  uint r; // 다음에 읽을 위치
  uint w; // 확정된 입력의 끝
  uint e; // 다음 글자를 넣을 위치
} cons;

// 콘솔에 대한 write 요청을 처리한다.
// 송신기가 바쁘면 UART 인터럽트를 기다리며 잠들 수 있다.
int
consolewrite(int user_src, uint64 src, int n)
{
  char buf[32]; // 사용자 메모리에서 작은 묶음으로 복사한다.
  int i = 0;

  while (i < n) {
    int nn = sizeof(buf);
    if (nn > n - i)
      nn = n - i;
    if (either_copyin(buf, user_src, src + i, nn) == -1)
      break;
    uartwrite(buf, nn);
    i += nn;
  }

  return i;
}

// 확정된 입력에서 최대 한 줄을 읽어 dst로 복사한다.
// user_dst가 참이면 사용자 버퍼로, 아니면 커널 버퍼로 보낸다.
int
consoleread(int user_dst, uint64 dst, int n)
{
  uint target;
  int c;
  char cbuf;

  target = n;
  acquire(&cons.lock);
  while (n > 0) {
    // 인터럽트 처리기가 입력을 확정할 때까지 기다린다.
    while (cons.r == cons.w) {
      if (killed(myproc())) {
        release(&cons.lock);
        return -1;
      }
      sleep_prepare(&cons.r);
      release(&cons.lock);
      sleep();
      acquire(&cons.lock);
    }

    c = cons.buf[cons.r++ % INPUT_BUF_SIZE];

    if (c == C('D')) { // 입력 끝
      if (n < target) {
        // 이미 복사한 글자가 있으면 먼저 그 길이를 반환한다.
        // Ctrl-D는 남겨 두어 다음 read가 0을 반환하게 한다.
        cons.r--;
      }
      break;
    }

    // 읽은 바이트를 호출자의 버퍼로 옮긴다.
    cbuf = c;
    if (either_copyout(user_dst, dst, &cbuf, 1) == -1)
      break;

    dst++;
    --n;

    if (c == '\n') {
      // 줄바꿈까지 전달했으므로 다음 줄은 다음 read에 남긴다.
      break;
    }
  }
  release(&cons.lock);

  return target - n;
}

// uartintr()이 수신한 문자마다 호출한다. 편집 중인 구간만 수정하다가
// 줄이 완성되면 w를 e까지 전진시켜 읽는 쪽에 한꺼번에 공개한다.
void
consoleintr(int c)
{
  acquire(&cons.lock);

  switch (c) {
  case C('P'): // 프로세스 목록 출력
    procdump();
    break;
  case C('U'): // 편집 중인 줄 지우기
    while (cons.e != cons.w &&
           cons.buf[(cons.e - 1) % INPUT_BUF_SIZE] != '\n') {
      cons.e--;
      consputc(BACKSPACE);
    }
    break;
  case C('H'): // 백스페이스
  case '\x7f': // 삭제 키
    if (cons.e != cons.w) {
      cons.e--;
      consputc(BACKSPACE);
    }
    break;
  default:
    if (c != 0 && cons.e - cons.r < INPUT_BUF_SIZE) {
      c = (c == '\r') ? '\n' : c;

      // 입력한 문자를 화면에도 표시한다.
      consputc(c);

      // 원형 버퍼의 편집 위치에 저장한다.
      cons.buf[cons.e++ % INPUT_BUF_SIZE] = c;

      if (c == '\n' || c == C('D') || cons.e - cons.r == INPUT_BUF_SIZE) {
        // 줄바꿈이나 Ctrl-D가 들어오면 읽는 쪽을 깨운다.
        // 버퍼가 가득 찬 경우에도 입력을 넘겨야 다음 문자를 받을 공간이 생긴다.
        cons.w = cons.e;
        wakeup(&cons.r);
      }
    }
    break;
  }

  release(&cons.lock);
}

// 콘솔 잠금과 직렬 포트를 초기화하고 장치 테이블에 등록한다.
void
consoleinit(void)
{
  initlock(&cons.lock, "cons");

  uartinit();

  // 콘솔 장치에 대한 read와 write가 위 두 함수로 연결된다.
  devsw[CONSOLE].read = consoleread;
  devsw[CONSOLE].write = consolewrite;
}
