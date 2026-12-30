// 프로세스 테이블이 가득 찼을 때 fork가 오류를 반환하는지 검사한다.
// 메모리가 먼저 바닥나지 않도록 Makefile에서 이 프로그램을 작게 링크한다.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

#define N 1000

// printf를 링크하지 않고 write로 문자열을 출력한다.
void
print(const char *s)
{
  write(1, s, strlen(s));
}

// 자식은 즉시 종료하지만 부모가 wait하기 전까지 좀비로
// 남아 테이블 한 칸을 차지한다.
void
forktest(void)
{
  int n, pid;

  print("fork test\n");

  for (n = 0; n < N; n++) {
    pid = fork();
    if (pid < 0)
      break;
    if (pid == 0)
      exit(0);
  }

  if (n == N) {
    print("fork claimed to work N times!\n");
    exit(1);
  }

  // 성공한 fork 수만큼만 자식을 회수해야 한다. 그 뒤의 wait는 -1이어야 한다.
  for (; n > 0; n--) {
    if (wait(0) < 0) {
      print("wait stopped early\n");
      exit(1);
    }
  }

  if (wait(0) != -1) {
    print("wait got too many\n");
    exit(1);
  }

  print("fork test OK\n");
}

// 모든 검사에 성공했을 때만 종료 상태 0을 돌려준다.
int
main(void)
{
  forktest();
  exit(0);
}
