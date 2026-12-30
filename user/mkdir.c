#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

// 경로마다 디렉터리 생성을 요청한다.
// 처음 실패한 경로를 표준 오류에 알리고 반복을 끝낸다.
int
main(int argc, char *argv[])
{
  int i;

  if (argc < 2) {
    fprintf(2, "Usage: mkdir files...\n");
    exit(1);
  }

  for (i = 1; i < argc; i++) {
    if (mkdir(argv[i]) < 0) {
      fprintf(2, "mkdir: %s failed to create\n", argv[i]);
      break;
    }
  }

  exit(0);
}
