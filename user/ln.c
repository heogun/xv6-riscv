#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

// 같은 아이노드를 가리키는 두 번째 이름을 만든다.
// 두 경로로 읽는 파일 내용은 같다.
int
main(int argc, char *argv[])
{
  if (argc != 3) {
    fprintf(2, "Usage: ln old new\n");
    exit(1);
  }
  if (link(argv[1], argv[2]) < 0)
    fprintf(2, "link %s %s: failed\n", argv[1], argv[2]);
  exit(0);
}
