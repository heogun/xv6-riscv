#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

// 파일 이름마다 자식 하나를 만들어 동시에 쓰면서 로그
// 공간 예약과 일괄 커밋을 시험한다.
// 예를 들어 logstress f1 f2 f3 f4는 네 파일에 동시에 쓴다.

#define BUFSZ 500

char buf[BUFSZ];

// 자식은 각자 파일 하나에 N번 쓰고 부모는 자식들의 종료 상태를 확인한다.
int
main(int argc, char **argv)
{
  int fd, n;
  enum { N = 250, SZ = 2000 };

  for (int i = 1; i < argc; i++) {
    int pid1 = fork();
    if (pid1 < 0) {
      printf("%s: fork failed\n", argv[0]);
      exit(1);
    }
    if (pid1 == 0) {
      fd = open(argv[i], O_CREATE | O_RDWR);
      if (fd < 0) {
        printf("%s: create %s failed\n", argv[0], argv[i]);
        exit(1);
      }
      // 주의. 원본은 500바이트인 buf를 여기와 아래 write에서
      // 2,000바이트짜리로 다뤄 버퍼 범위를 벗어난다.
      memset(buf, '0' + i, SZ);
      for (i = 0; i < N; i++) {
        if ((n = write(fd, buf, SZ)) != SZ) {
          printf("write failed %d\n", n);
          exit(1);
        }
      }
      exit(0);
    }
  }
  int xstatus;
  for (int i = 1; i < argc; i++) {
    wait(&xstatus);
    if (xstatus != 0)
      exit(xstatus);
  }
  return 0;
}
