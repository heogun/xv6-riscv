// 여러 프로세스가 각자 파일을 쓰고 다시 읽어 디스크 요청이 겹치게 한다.

// 초기 xv6의 IDE 드라이버에서는 iderw가 idequeue를
// 순회한 뒤에 잠금을 잡도록 바꾸면
// 경쟁 상태가 생겼다. 아래 지연 코드는 당시 문제를 재현하던 예다.
// 이 RISC-V 버전은 VirtIO 디스크를 사용한다.
//    for (i = 0; i < 40000; i++)
//      asm volatile("");

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fs.h"
#include "kernel/fcntl.h"

// fork가 모두 성공하면 부모는 반복을 멈추고 자식만 다음
// 자식을 만들어 총 다섯 프로세스가 된다.
int
main(int argc, char *argv[])
{
  int fd, i;
  char path[] = "stressfs0";
  char data[512];

  printf("stressfs starting\n");
  memset(data, 'a', sizeof(data));

  for (i = 0; i < 4; i++)
    if (fork() > 0)
      break;

  printf("write %d\n", i);

  // 각 프로세스가 반복을 멈춘 시점의 i를 이용해 서로 다른 파일 이름을 만든다.
  path[8] += i;
  fd = open(path, O_CREATE | O_RDWR);
  for (i = 0; i < 20; i++) {
    // printf(fd, "%d\n", i);
    write(fd, data, sizeof(data));
  }
  close(fd);

  printf("read\n");

  fd = open(path, O_RDONLY);
  for (i = 0; i < 20; i++)
    read(fd, data, sizeof(data));
  close(fd);

  // 직접 만든 자식이 끝나기를 기다린다. 마지막 프로세스에는 기다릴 자식이 없다.
  wait(0);

  exit(0);
}
