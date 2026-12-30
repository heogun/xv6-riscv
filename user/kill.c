#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

// 인자로 받은 PID를 차례로 정수로 바꿔 종료를 요청한다.
// 대상이 종료할 때까지 기다리지는 않는다.
int
main(int argc, char **argv)
{
  int i;

  if (argc < 2) {
    fprintf(2, "usage: kill pid...\n");
    exit(1);
  }
  for (i = 1; i < argc; i++)
    kill(atoi(argv[i]));
  exit(0);
}
