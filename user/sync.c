#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

// 진행 중인 파일 시스템 변경이 커밋될 때까지 기다리는
// sync 시스템 호출을 실행한다.
int
main(int argc, char *argv[])
{
  sync();
  exit(0);
}
