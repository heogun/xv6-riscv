#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

// 각 경로의 디렉터리 항목을 지운다.
// 다른 링크나 열린 파일 참조가 남아 있으면 데이터는 유지된다.
int
main(int argc, char *argv[])
{
  int i;

  if (argc < 2) {
    fprintf(2, "Usage: rm files...\n");
    exit(1);
  }

  for (i = 1; i < argc; i++) {
    if (unlink(argv[i]) < 0) {
      fprintf(2, "rm: %s failed to delete\n", argv[i]);
      break;
    }
  }

  exit(0);
}
