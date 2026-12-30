#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

// 열린 파일의 마지막 이름을 지운 뒤 test-xv6.py가
// 재부팅하여 아이노드 회수를 검사한다.

#define BUFSZ 500

char buf[BUFSZ];

// 이름을 지우기 전 아이노드 번호를 기록해 두고, 지운 뒤에는
// 같은 경로로 열 수 없는지 확인한다.
int
main(int argc, char **argv)
{
  int fd = 0;
  char *s = argv[0];
  struct stat st;
  char *ff = "file0";

  if ((fd = open(ff, O_CREATE | O_WRONLY)) < 0) {
    printf("%s: open failed\n", s);
    exit(1);
  }
  if (fstat(fd, &st) < 0) {
    fprintf(2, "%s: cannot stat %s\n", s, "ff");
    exit(1);
  }
  if (unlink(ff) < 0) {
    printf("%s: unlink failed\n", s);
    exit(1);
  }
  if (open(ff, O_RDONLY) != -1) {
    printf("%s: open successed\n", s);
    exit(1);
  }
  printf("wait for kill and reclaim %d\n", st.ino);
  // fd가 마지막 참조를 유지하도록 테스트가 QEMU를 멈출 때까지 기다린다.
  for (;;)
    pause(1000);
}
