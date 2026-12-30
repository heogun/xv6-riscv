#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

// 명령 이름인 argv[0]은 건너뛴다. 인자 사이에는 공백을,
// 마지막 인자 뒤에는 줄바꿈을 쓴다.
int
main(int argc, char *argv[])
{
  int i;

  for (i = 1; i < argc; i++) {
    write(1, argv[i], strlen(argv[i]));
    if (i + 1 < argc) {
      write(1, " ", 1);
    } else {
      write(1, "\n", 1);
    }
  }
  exit(0);
}
