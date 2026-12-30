// 두 프로세스가 무작위로 시스템 호출을 반복한다. 같은 경로를 동시에 조작하고
// 프로세스와 메모리를 만들고 없애면서 자원 누수와 경쟁 상태를 드러낸다.

#include "kernel/param.h"
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fs.h"
#include "kernel/fcntl.h"
#include "kernel/syscall.h"
#include "kernel/memlayout.h"
#include "kernel/riscv.h"

// FreeBSD에서 가져온 의사 난수 생성기다.
int
do_rand(unsigned long *ctx)
{
  // 31비트 범위를 넘기지 않고 x = (7^5 × x) mod (2^31 - 1)을 계산한다.
  // 2^31 - 1 = 127773 × 7^5 + 2836 관계를 이용해 곱셈을 나눈다.
  // Park와 Miller, “Random number generators: good ones are hard to find”,
  // Communications of the ACM 31권 10호, 1988년 10월, 1195쪽 참조.
  long hi, lo, x;

  // 입력을 [1, 0x7ffffffe] 범위로 옮긴다.
  x = (*ctx % 0x7ffffffe) + 1;
  hi = x / 127773;
  lo = x % 127773;
  x = 16807 * lo - 2836 * hi;
  if (x < 0)
    x += 0x7fffffff;
  // 결과를 [0, 0x7ffffffd] 범위로 되돌린다.
  x--;
  *ctx = x;
  return (x);
}

unsigned long rand_next = 1;

// 다음 연산을 고를 때마다 이 프로세스의 난수 상태를 갱신한다.
int
rand(void)
{
  return (do_rand(&rand_next));
}

// 작업자 하나가 계속 실행할 반복문이다.
// 500회마다 A나 B를 출력해 양쪽의 진행을 확인한다.
void
go(int which_child)
{
  int fd = -1;
  static char buf[999];
  char *break0 = sbrk(0);
  uint64 iters = 0;

  mkdir("grindir");
  if (chdir("grindir") != 0) {
    printf("grind: chdir grindir failed\n");
    exit(1);
  }
  chdir("/");

  while (1) {
    iters++;
    if ((iters % 500) == 0)
      write(1, which_child ? "B" : "A", 1);
    // 여러 경로가 같은 a와 b를 가리키도록 만들어 생성,
    // 삭제, 링크가 서로 경합하게 한다.
    int what = rand() % 23;
    if (what == 1) {
      close(open("grindir/../a", O_CREATE | O_RDWR));
    } else if (what == 2) {
      close(open("grindir/../grindir/../b", O_CREATE | O_RDWR));
    } else if (what == 3) {
      unlink("grindir/../a");
    } else if (what == 4) {
      if (chdir("grindir") != 0) {
        printf("grind: chdir grindir failed\n");
        exit(1);
      }
      unlink("../b");
      chdir("/");
    } else if (what == 5) {
      close(fd);
      fd = open("/grindir/../a", O_CREATE | O_RDWR);
    } else if (what == 6) {
      close(fd);
      fd = open("/./grindir/./../b", O_CREATE | O_RDWR);
    } else if (what == 7) {
      write(fd, buf, sizeof(buf));
    } else if (what == 8) {
      read(fd, buf, sizeof(buf));
    } else if (what == 9) {
      mkdir("grindir/../a");
      close(open("a/../a/./a", O_CREATE | O_RDWR));
      unlink("a/a");
    } else if (what == 10) {
      mkdir("/../b");
      close(open("grindir/../b/b", O_CREATE | O_RDWR));
      unlink("b/b");
    } else if (what == 11) {
      unlink("b");
      link("../grindir/./../a", "../b");
    } else if (what == 12) {
      unlink("../grindir/../a");
      link(".././b", "/grindir/../a");
    } else if (what == 13) {
      // 단순한 자식 생성부터 여러 세대의 동시 종료까지 시험한다.
      int pid = fork();
      if (pid == 0) {
        exit(0);
      } else if (pid < 0) {
        printf("grind: fork failed\n");
        exit(1);
      }
      wait(0);
    } else if (what == 14) {
      int pid = fork();
      if (pid == 0) {
        fork();
        fork();
        exit(0);
      } else if (pid < 0) {
        printf("grind: fork failed\n");
        exit(1);
      }
      wait(0);
    } else if (what == 15) {
      // 페이지 크기의 배수가 아닌 양을 늘렸다가 다른
      // 반복에서 처음 크기로 되돌린다.
      sbrk(6011);
    } else if (what == 16) {
      if (sbrk(0) > break0)
        sbrk(-(sbrk(0) - break0));
    } else if (what == 17) {
      int pid = fork();
      if (pid == 0) {
        close(open("a", O_CREATE | O_RDWR));
        exit(0);
      } else if (pid < 0) {
        printf("grind: fork failed\n");
        exit(1);
      }
      if (chdir("../grindir/..") != 0) {
        printf("grind: chdir failed\n");
        exit(1);
      }
      kill(pid);
      wait(0);
    } else if (what == 18) {
      int pid = fork();
      if (pid == 0) {
        kill(getpid());
        exit(0);
      } else if (pid < 0) {
        printf("grind: fork failed\n");
        exit(1);
      }
      wait(0);
    } else if (what == 19) {
      // 여러 자식이 한 파이프를 물려받아 각자 한 바이트씩 쓰고 읽는다.
      int fds[2];
      if (pipe(fds) < 0) {
        printf("grind: pipe failed\n");
        exit(1);
      }
      int pid = fork();
      if (pid == 0) {
        fork();
        fork();
        if (write(fds[1], "x", 1) != 1)
          printf("grind: pipe write failed\n");
        char c;
        if (read(fds[0], &c, 1) != 1)
          printf("grind: pipe read failed\n");
        exit(0);
      } else if (pid < 0) {
        printf("grind: fork failed\n");
        exit(1);
      }
      close(fds[0]);
      close(fds[1]);
      wait(0);
    } else if (what == 20) {
      int pid = fork();
      if (pid == 0) {
        unlink("a");
        mkdir("a");
        // 현재 디렉터리가 경로에서 사라진 상태로 그 안에
        // 새 항목을 만들려고 시도한다.
        chdir("a");
        unlink("../a");
        fd = open("x", O_CREATE | O_RDWR);
        unlink("x");
        exit(0);
      } else if (pid < 0) {
        printf("grind: fork failed\n");
        exit(1);
      }
      wait(0);
    } else if (what == 21) {
      unlink("c");
      // 파일 하나를 만들고 쓸 자원은 남아 있어야 한다.
      // 아이노드, 파일 디스크립터, 블록 누수를 검사한다.
      int fd1 = open("c", O_CREATE | O_RDWR);
      if (fd1 < 0) {
        printf("grind: create c failed\n");
        exit(1);
      }
      if (write(fd1, "x", 1) != 1) {
        printf("grind: write c failed\n");
        exit(1);
      }
      struct stat st;
      if (fstat(fd1, &st) != 0) {
        printf("grind: fstat failed\n");
        exit(1);
      }
      if (st.size != 1) {
        printf("grind: fstat reports wrong size %d\n", (int)st.size);
        exit(1);
      }
      if (st.ino > 200) {
        printf("grind: fstat reports crazy i-number %d\n", st.ino);
        exit(1);
      }
      close(fd1);
      unlink("c");
    } else if (what == 22) {
      // echo hi의 출력을 aa로 cat에 보내고, cat의 출력은 bb로
      // 돌려받아 내용과 종료 상태를 검사한다.
      int aa[2], bb[2];
      if (pipe(aa) < 0) {
        fprintf(2, "grind: pipe failed\n");
        exit(1);
      }
      if (pipe(bb) < 0) {
        fprintf(2, "grind: pipe failed\n");
        exit(1);
      }
      int pid1 = fork();
      if (pid1 == 0) {
        close(bb[0]);
        close(bb[1]);
        close(aa[0]);
        close(1);
        if (dup(aa[1]) != 1) {
          fprintf(2, "grind: dup failed\n");
          exit(1);
        }
        close(aa[1]);
        char *args[3] = {"echo", "hi", 0};
        exec("grindir/../echo", args);
        fprintf(2, "grind: echo: not found\n");
        exit(2);
      } else if (pid1 < 0) {
        fprintf(2, "grind: fork failed\n");
        exit(3);
      }
      int pid2 = fork();
      if (pid2 == 0) {
        close(aa[1]);
        close(bb[0]);
        close(0);
        if (dup(aa[0]) != 0) {
          fprintf(2, "grind: dup failed\n");
          exit(4);
        }
        close(aa[0]);
        close(1);
        if (dup(bb[1]) != 1) {
          fprintf(2, "grind: dup failed\n");
          exit(5);
        }
        close(bb[1]);
        char *args[2] = {"cat", 0};
        exec("/cat", args);
        fprintf(2, "grind: cat: not found\n");
        exit(6);
      } else if (pid2 < 0) {
        fprintf(2, "grind: fork failed\n");
        exit(7);
      }
      close(aa[0]);
      close(aa[1]);
      close(bb[1]);
      char buf[4] = {0, 0, 0, 0};
      read(bb[0], buf + 0, 1);
      read(bb[0], buf + 1, 1);
      read(bb[0], buf + 2, 1);
      close(bb[0]);
      int st1, st2;
      wait(&st1);
      wait(&st2);
      if (st1 != 0 || st2 != 0 || strcmp(buf, "hi\n") != 0) {
        printf("grind: exec pipeline failed %d %d \"%s\"\n", st1, st2, buf);
        exit(1);
      }
    }
  }
}

// 서로 다른 난수열로 작업자 둘을 실행한다.
// 먼저 끝난 작업자가 실패하면 나머지도 중단한다.
void
iter()
{
  unlink("a");
  unlink("b");

  int pid1 = fork();
  if (pid1 < 0) {
    printf("grind: fork failed\n");
    exit(1);
  }
  if (pid1 == 0) {
    rand_next ^= 31;
    go(0);
    exit(0);
  }

  int pid2 = fork();
  if (pid2 < 0) {
    printf("grind: fork failed\n");
    exit(1);
  }
  if (pid2 == 0) {
    rand_next ^= 7177;
    go(1);
    exit(0);
  }

  int st1 = -1;
  wait(&st1);
  if (st1 != 0) {
    kill(pid1);
    kill(pid2);
  }
  int st2 = -1;
  wait(&st2);

  exit(0);
}

// 한 차례 실행이 끝나면 잠시 기다리고 난수의 시작값을 바꿔 다시 실행한다.
int
main()
{
  while (1) {
    int pid = fork();
    if (pid == 0) {
      iter();
      exit(0);
    }
    if (pid > 0) {
      wait(0);
    }
    pause(20);
    rand_next += 1;
  }
}
