// 커널이 처음 실행하는 사용자 프로그램이다.
// 콘솔을 열고 셸을 시작하며 고아 프로세스를 회수한다.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/spinlock.h"
#include "kernel/sleeplock.h"
#include "kernel/fs.h"
#include "kernel/file.h"
#include "user/user.h"
#include "kernel/fcntl.h"

char *argv[] = {"sh", 0};

// 아직 열린 파일이 없으므로 처음 연 콘솔이 표준 입력(0)이 된다.
int
main(void)
{
  int pid, wpid;

  if (open("console", O_RDWR) < 0) {
    mknod("console", CONSOLE, 0);
    open("console", O_RDWR);
  }
  dup(0); // 같은 콘솔을 표준 출력(1)으로 연결한다.
  dup(0); // 표준 오류(2)도 같은 장치에 연결한다.

  for (;;) {
    printf("init: starting sh\n");
    pid = fork();
    if (pid < 0) {
      printf("init: fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      exec("sh", argv);
      printf("init: exec sh failed\n");
      exit(1);
    }

    for (;;) {
      // init이 직접 만든 셸과 다른 부모에게서 넘겨받은
      // 자식 모두 wait의 대상이다.
      wpid = wait((int *)0);
      if (wpid == pid) {
        // 셸이 끝났으므로 바깥 반복문에서 새 셸을 실행한다.
        break;
      } else if (wpid < 0) {
        printf("init: wait returned an error\n");
        exit(1);
      } else {
        // 고아 프로세스 하나를 회수했다. 기존 셸은 계속 실행한다.
      }
    }
  }
}
