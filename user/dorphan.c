#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

// 현재 작업 디렉터리의 이름을 지워 고립된 디렉터리를 만든다.
// test-xv6.py가 강제 종료 후 재부팅해 커널의 아이노드 회수를 확인한다.

#define BUFSZ 500

char buf[BUFSZ];

// chdir로 참조를 유지한 채 부모 디렉터리에 있는 dd 항목만 지운다.
int
main(int argc, char **argv)
{
  char *s = argv[0];

  if (mkdir("dd") != 0) {
    printf("%s: mkdir dd failed\n", s);
    exit(1);
  }

  if (chdir("dd") != 0) {
    printf("%s: chdir dd failed\n", s);
    exit(1);
  }

  if (unlink("../dd") < 0) {
    printf("%s: unlink failed\n", s);
    exit(1);
  }
  printf("wait for kill and reclaim\n");
  // 정상 종료하면 참조가 풀리므로 테스트가 QEMU를 멈출 때까지 기다린다.
  for (;;)
    pause(1000);
}
