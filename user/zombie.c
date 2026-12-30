// 부모가 wait하지 않은 채 종료하면 남은 좀비 자식을
// init이 넘겨받는 상황을 만든다.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

// 부모만 잠시 멈추고 자식은 바로 exit로 진행한다.
int
main(void)
{
  if (fork() > 0)
    pause(5); // 자식이 먼저 종료할 시간을 준다.
  exit(0);
}
