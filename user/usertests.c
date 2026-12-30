#include "kernel/param.h"
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fs.h"
#include "kernel/fcntl.h"
#include "kernel/syscall.h"
#include "kernel/memlayout.h"
#include "kernel/riscv.h"

// xv6 시스템 호출의 동작과 오류 처리를 검사한다. 인자가 없으면 전체를,
// usertests 이름 형식으로 실행하면 해당 검사만 수행한다.
// 각 검사는 별도 자식에서 실행한다.
// 부모가 종료 상태를 보고 OK 또는 FAILED를 출력한다.
// 잘못된 접근을 의도한 검사에서는 커널이 usertrap 메시지를
// 출력해도 최종 결과가 OK일 수 있다.

#define BUFSZ ((MAXOPBLOCKS + 2) * BSIZE)

char buf[BUFSZ];

// 빠른 검사 모음이다. -q를 주면 이 목록만 실행하고
// 시간이 오래 걸리는 검사는 건너뛴다.

// 파일, 콘솔, 파이프에 쓸 때 커널이 읽을 수 없는 사용자 버퍼를 넘긴다.
// copyin이 거부한 주소에서 데이터를 가져온 것으로 보고하면 안 된다.
void
copyin(char *s)
{
  uint64 addrs[] = {0x80000000LL, 0x3fffffe000, 0x3ffffff000, 0x4000000000,
                    0xffffffffffffffff};

  for (int ai = 0; ai < sizeof(addrs) / sizeof(addrs[0]); ai++) {
    uint64 addr = addrs[ai];

    int fd = open("copyin1", O_CREATE | O_WRONLY);
    if (fd < 0) {
      printf("open(copyin1) failed\n");
      exit(1);
    }
    int n = write(fd, (void *)addr, 8192);
    if (n >= 0) {
      printf("write(fd, %p, 8192) returned %d, not -1\n", (void *)addr, n);
      exit(1);
    }
    close(fd);
    unlink("copyin1");

    n = write(1, (char *)addr, 8192);
    if (n > 0) {
      printf("write(1, %p, 8192) returned %d, not -1 or 0\n", (void *)addr, n);
      exit(1);
    }

    int fds[2];
    if (pipe(fds) < 0) {
      printf("pipe() failed\n");
      exit(1);
    }
    n = write(fds[1], (char *)addr, 8192);
    if (n > 0) {
      printf("write(pipe, %p, 8192) returned %d, not -1 or 0\n", (void *)addr,
             n);
      exit(1);
    }
    close(fds[0]);
    close(fds[1]);
  }
}

// 파일과 파이프를 읽을 때 쓰기 권한이 없거나
// 매핑되지 않은 주소를 목적지로 넘긴다.
// copyout이 그 주소에 데이터를 썼다고 보고하면 실패다.
void
copyout(char *s)
{
  uint64 addrs[] = {0LL,          0x80000000LL, 0x3fffffe000,
                    0x3ffffff000, 0x4000000000, 0xffffffffffffffff};

  for (int ai = 0; ai < sizeof(addrs) / sizeof(addrs[0]); ai++) {
    uint64 addr = addrs[ai];

    int fd = open("README", 0);
    if (fd < 0) {
      printf("open(README) failed\n");
      exit(1);
    }
    int n = read(fd, (void *)addr, 8192);
    if (n > 0) {
      printf("read(fd, %p, 8192) returned %d, not -1 or 0\n", (void *)addr, n);
      exit(1);
    }
    close(fd);

    int fds[2];
    if (pipe(fds) < 0) {
      printf("pipe() failed\n");
      exit(1);
    }
    n = write(fds[1], "x", 1);
    if (n != 1) {
      printf("pipe write failed\n");
      exit(1);
    }
    n = read(fds[0], (void *)addr, 8192);
    if (n > 0) {
      printf("read(pipe, %p, 8192) returned %d, not -1 or 0\n", (void *)addr,
             n);
      exit(1);
    }
    close(fds[0]);
    close(fds[1]);
  }
}

// 문자열을 받는 시스템 호출이 잘못된 사용자 포인터를 거부하는지 확인한다.
void
copyinstr1(char *s)
{
  uint64 addrs[] = {0x80000000LL, 0x3fffffe000, 0x3ffffff000, 0x4000000000,
                    0xffffffffffffffff};

  for (int ai = 0; ai < sizeof(addrs) / sizeof(addrs[0]); ai++) {
    uint64 addr = addrs[ai];

    int fd = open((char *)addr, O_CREATE | O_WRONLY);
    if (fd >= 0) {
      printf("open(%p) returned %d, not -1\n", (void *)addr, fd);
      exit(1);
    }
  }
}

// 문자열 본문만으로 커널 버퍼가 꽉 차면 끝의 널 문자까지 복사할 수 없다.
// 이때 잘린 이름이나 인자를 받아들이지 않고 요청을 거부해야 한다.
void
copyinstr2(char *s)
{
  char b[MAXPATH + 1];

  for (int i = 0; i < MAXPATH; i++)
    b[i] = 'x';
  b[MAXPATH] = '\0';

  int ret = unlink(b);
  if (ret != -1) {
    printf("unlink(%s) returned %d, not -1\n", b, ret);
    exit(1);
  }

  int fd = open(b, O_CREATE | O_WRONLY);
  if (fd != -1) {
    printf("open(%s) returned %d, not -1\n", b, fd);
    exit(1);
  }

  ret = link(b, b);
  if (ret != -1) {
    printf("link(%s, %s) returned %d, not -1\n", b, b, ret);
    exit(1);
  }

  char *args[] = {"xx", 0};
  ret = exec(b, args);
  if (ret != -1) {
    printf("exec(%s) returned %d, not -1\n", b, fd);
    exit(1);
  }

  int pid = fork();
  if (pid < 0) {
    printf("fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    static char big[PGSIZE + 1];
    for (int i = 0; i < PGSIZE; i++)
      big[i] = 'x';
    big[PGSIZE] = '\0';
    char *args2[] = {big, big, big, 0};
    ret = exec("echo", args2);
    if (ret != -1) {
      printf("exec(echo, BIG) returned %d, not -1\n", fd);
      exit(1);
    }
    exit(747); // 예상대로 exec가 실패했음을 부모에게 알리는 값
  }

  int st = 0;
  wait(&st);
  if (st != 747) {
    printf("exec(echo, BIG) succeeded, should have failed\n");
    exit(1);
  }
}

// 마지막 사용자 페이지가 끝날 때까지 널 문자가 없는
// 문자열을 커널이 거부하는지 확인한다.
void
copyinstr3(char *s)
{
  sbrk(8192);
  uint64 top = (uint64)sbrk(0);
  if ((top % PGSIZE) != 0) {
    sbrk(PGSIZE - (top % PGSIZE));
  }
  top = (uint64)sbrk(0);
  if (top % PGSIZE) {
    printf("oops\n");
    exit(1);
  }

  char *b = (char *)(top - 1);
  *b = 'x';

  int ret = unlink(b);
  if (ret != -1) {
    printf("unlink(%s) returned %d, not -1\n", b, ret);
    exit(1);
  }

  int fd = open(b, O_CREATE | O_WRONLY);
  if (fd != -1) {
    printf("open(%s) returned %d, not -1\n", b, fd);
    exit(1);
  }

  ret = link(b, b);
  if (ret != -1) {
    printf("link(%s, %s) returned %d, not -1\n", b, b, ret);
    exit(1);
  }

  char *args[] = {"xx", 0};
  ret = exec(b, args);
  if (ret != -1) {
    printf("exec(%s) returned %d, not -1\n", b, fd);
    exit(1);
  }
}

// sbrk로 반환한 영역은 더 이상 파일 입출력의 원본이나 목적지가 될 수 없다.
void
rwsbrk(char *s)
{
  int fd, n;

  uint64 a = (uint64)sbrk(8192);

  if (a == (uint64)SBRK_ERROR) {
    printf("sbrk(rwsbrk) failed\n");
    exit(1);
  }

  if (sbrk(-8192) == SBRK_ERROR) {
    printf("sbrk(rwsbrk) shrink failed\n");
    exit(1);
  }

  fd = open("rwsbrk", O_CREATE | O_WRONLY);
  if (fd < 0) {
    printf("open(rwsbrk) failed\n");
    exit(1);
  }
  n = write(fd, (void *)(a + PGSIZE), 1024);
  if (n >= 0) {
    printf("write(fd, %p, 1024) returned %d, not -1\n", (void *)a + PGSIZE, n);
    exit(1);
  }
  close(fd);
  unlink("rwsbrk");

  fd = open("README", O_RDONLY);
  if (fd < 0) {
    printf("open(README) failed\n");
    exit(1);
  }
  n = read(fd, (void *)(a + PGSIZE), 10);
  if (n >= 0) {
    printf("read(fd, %p, 10) returned %d, not -1\n", (void *)a + PGSIZE, n);
    exit(1);
  }
  close(fd);

  exit(0);
}

// O_TRUNC로 파일을 비우면 기존 디스크립터에서도 새 크기가 보여야 한다.
// 다만 각자 열 때 얻은 오프셋은 유지되므로 다시 쓴 뒤
// 읽히는 길이는 다를 수 있다.
void
truncate1(char *s)
{
  char buf[32];

  unlink("truncfile");
  int fd1 = open("truncfile", O_CREATE | O_WRONLY | O_TRUNC);
  write(fd1, "abcd", 4);
  close(fd1);

  int fd2 = open("truncfile", O_RDONLY);
  int n = read(fd2, buf, sizeof(buf));
  if (n != 4) {
    printf("%s: read %d bytes, wanted 4\n", s, n);
    exit(1);
  }

  fd1 = open("truncfile", O_WRONLY | O_TRUNC);

  int fd3 = open("truncfile", O_RDONLY);
  n = read(fd3, buf, sizeof(buf));
  if (n != 0) {
    printf("aaa fd3=%d\n", fd3);
    printf("%s: read %d bytes, wanted 0\n", s, n);
    exit(1);
  }

  n = read(fd2, buf, sizeof(buf));
  if (n != 0) {
    printf("bbb fd2=%d\n", fd2);
    printf("%s: read %d bytes, wanted 0\n", s, n);
    exit(1);
  }

  write(fd1, "abcdef", 6);

  n = read(fd3, buf, sizeof(buf));
  if (n != 6) {
    printf("%s: read %d bytes, wanted 6\n", s, n);
    exit(1);
  }

  n = read(fd2, buf, sizeof(buf));
  if (n != 2) {
    printf("%s: read %d bytes, wanted 2\n", s, n);
    exit(1);
  }

  unlink("truncfile");

  close(fd1);
  close(fd2);
  close(fd3);
}

// 다른 디스크립터가 파일을 비워 기존 오프셋이 파일 끝을 넘어간 상황이다.
// xv6는 이 위치에서 쓰면 오류를 반환해야 하며 커널은 계속 동작해야 한다.
void
truncate2(char *s)
{
  unlink("truncfile");

  int fd1 = open("truncfile", O_CREATE | O_TRUNC | O_WRONLY);
  write(fd1, "abcd", 4);

  int fd2 = open("truncfile", O_TRUNC | O_WRONLY);

  int n = write(fd1, "x", 1);
  if (n != -1) {
    printf("%s: write returned %d, expected -1\n", s, n);
    exit(1);
  }

  unlink("truncfile");
  close(fd1);
  close(fd2);
}

// 한 프로세스가 읽고 쓰는 동안 다른 프로세스가 같은 파일을
// 반복해서 비워도 안전한지 검사한다.
void
truncate3(char *s)
{
  int pid, xstatus;

  close(open("truncfile", O_CREATE | O_TRUNC | O_WRONLY));

  pid = fork();
  if (pid < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }

  if (pid == 0) {
    for (int i = 0; i < 100; i++) {
      char buf[32];
      int fd = open("truncfile", O_WRONLY);
      if (fd < 0) {
        printf("%s: open failed\n", s);
        exit(1);
      }
      int n = write(fd, "1234567890", 10);
      if (n != 10) {
        printf("%s: write got %d, expected 10\n", s, n);
        exit(1);
      }
      close(fd);
      fd = open("truncfile", O_RDONLY);
      read(fd, buf, sizeof(buf));
      close(fd);
    }
    exit(0);
  }

  for (int i = 0; i < 150; i++) {
    int fd = open("truncfile", O_CREATE | O_WRONLY | O_TRUNC);
    if (fd < 0) {
      printf("%s: open failed\n", s);
      exit(1);
    }
    int n = write(fd, "xxx", 3);
    if (n != 3) {
      printf("%s: write got %d, expected 3\n", s, n);
      exit(1);
    }
    close(fd);
  }

  wait(&xstatus);
  unlink("truncfile");
  exit(xstatus);
}

// 현재 디렉터리의 이름을 지우고 이동한다.
// chdir의 마지막 iput은 트랜잭션 안에서 실행돼야 한다.
void
iputtest(char *s)
{
  if (mkdir("iputdir") < 0) {
    printf("%s: mkdir failed\n", s);
    exit(1);
  }
  if (chdir("iputdir") < 0) {
    printf("%s: chdir iputdir failed\n", s);
    exit(1);
  }
  if (unlink("../iputdir") < 0) {
    printf("%s: unlink ../iputdir failed\n", s);
    exit(1);
  }
  if (chdir("/") < 0) {
    printf("%s: chdir / failed\n", s);
    exit(1);
  }
}

// 이름이 지워진 작업 디렉터리의 마지막 참조를 exit가
// 트랜잭션 안에서 놓는지 확인한다.
void
exitiputtest(char *s)
{
  int pid, xstatus;

  pid = fork();
  if (pid < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }
  if (pid == 0) {
    if (mkdir("iputdir") < 0) {
      printf("%s: mkdir failed\n", s);
      exit(1);
    }
    if (chdir("iputdir") < 0) {
      printf("%s: child chdir failed\n", s);
      exit(1);
    }
    if (unlink("../iputdir") < 0) {
      printf("%s: unlink ../iputdir failed\n", s);
      exit(1);
    }
    exit(0);
  }
  wait(&xstatus);
  exit(xstatus);
}

// 디렉터리를 쓰기 모드로 열다 실패할 때도 마지막
// iput은 트랜잭션 안에 있어야 한다.
// 부모가 디렉터리 이름을 지우는 시점과 자식의 open이 겹쳐야 이 경로가 드러난다.
// 원본이 제안하는 재현 방법은 sys_open의 namei 직후 yield()를 10,000번 호출해
// 두 동작이 겹치기 쉬워지도록 하는 것이다. 기본 커널에는 그 지연이 없다.
void
openiputtest(char *s)
{
  int pid, xstatus;

  if (mkdir("oidir") < 0) {
    printf("%s: mkdir oidir failed\n", s);
    exit(1);
  }
  pid = fork();
  if (pid < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }
  if (pid == 0) {
    int fd = open("oidir", O_RDWR);
    if (fd >= 0) {
      printf("%s: open directory for write succeeded\n", s);
      exit(1);
    }
    exit(0);
  }
  pause(1);
  if (unlink("oidir") != 0) {
    printf("%s: unlink failed\n", s);
    exit(1);
  }
  wait(&xstatus);
  exit(xstatus);
}

// 기본 파일 시스템 검사

// 존재하는 파일과 없는 경로를 열어 성공과 실패를 구분한다.
void
opentest(char *s)
{
  int fd;

  fd = open("echo", 0);
  if (fd < 0) {
    printf("%s: open echo failed!\n", s);
    exit(1);
  }
  close(fd);
  fd = open("doesnotexist", 0);
  if (fd >= 0) {
    printf("%s: open doesnotexist succeeded!\n", s);
    exit(1);
  }
}

// 짧은 쓰기를 반복한 뒤 파일을 처음부터 읽어 누적된 크기를 확인한다.
void
writetest(char *s)
{
  int fd;
  int i;
  enum { N = 100, SZ = 10 };

  fd = open("small", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("%s: error: creat small failed!\n", s);
    exit(1);
  }
  for (i = 0; i < N; i++) {
    if (write(fd, "aaaaaaaaaa", SZ) != SZ) {
      printf("%s: error: write aa %d new file failed\n", s, i);
      exit(1);
    }
    if (write(fd, "bbbbbbbbbb", SZ) != SZ) {
      printf("%s: error: write bb %d new file failed\n", s, i);
      exit(1);
    }
  }
  close(fd);
  fd = open("small", O_RDONLY);
  if (fd < 0) {
    printf("%s: error: open small failed!\n", s);
    exit(1);
  }
  i = read(fd, buf, N * SZ * 2);
  if (i != N * SZ * 2) {
    printf("%s: read failed\n", s);
    exit(1);
  }
  close(fd);

  if (unlink("small") < 0) {
    printf("%s: unlink small failed\n", s);
    exit(1);
  }
}

// 각 블록에 순번을 넣고 다시 읽어 직접 블록과 간접 블록의
// 경계를 넘어도 순서가 맞는지 검사한다.
void
writebig(char *s)
{
  int i, fd, n;

  fd = open("big", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("%s: error: creat big failed!\n", s);
    exit(1);
  }

  for (i = 0; i < MAXFILE; i++) {
    ((int *)buf)[0] = i;
    if (write(fd, buf, BSIZE) != BSIZE) {
      printf("%s: error: write big file failed i=%d\n", s, i);
      exit(1);
    }
  }

  close(fd);

  fd = open("big", O_RDONLY);
  if (fd < 0) {
    printf("%s: error: open big failed!\n", s);
    exit(1);
  }

  n = 0;
  for (;;) {
    i = read(fd, buf, BSIZE);
    if (i == 0) {
      if (n != MAXFILE) {
        printf("%s: read only %d blocks from big", s, n);
        exit(1);
      }
      break;
    } else if (i != BSIZE) {
      printf("%s: read failed %d\n", s, i);
      exit(1);
    }
    if (((int *)buf)[0] != n) {
      printf("%s: read content of block %d is %d\n", s, n, ((int *)buf)[0]);
      exit(1);
    }
    n++;
  }
  close(fd);
  if (unlink("big") < 0) {
    printf("%s: unlink big failed\n", s);
    exit(1);
  }
}

// 파일 여러 개를 만들고 지우면서 디렉터리 항목 할당과 회수를 반복한다.
void
createtest(char *s)
{
  int i, fd;
  enum { N = 52 };

  char name[3];
  name[0] = 'a';
  name[2] = '\0';
  for (i = 0; i < N; i++) {
    name[1] = '0' + i;
    fd = open(name, O_CREATE | O_RDWR);
    close(fd);
  }
  name[0] = 'a';
  name[2] = '\0';
  for (i = 0; i < N; i++) {
    name[1] = '0' + i;
    unlink(name);
  }
}

// 디렉터리를 만들고 그 안으로 이동했다가 부모로 돌아와 삭제한다.
void
dirtest(char *s)
{
  if (mkdir("dir0") < 0) {
    printf("%s: mkdir failed\n", s);
    exit(1);
  }

  if (chdir("dir0") < 0) {
    printf("%s: chdir dir0 failed\n", s);
    exit(1);
  }

  if (chdir("..") < 0) {
    printf("%s: chdir .. failed\n", s);
    exit(1);
  }

  if (unlink("dir0") < 0) {
    printf("%s: unlink dir0 failed\n", s);
    exit(1);
  }
}

// 자식의 표준 출력을 파일로 돌리고 echo를 실행한다. 부모가 결과를 읽어
// exec 이후에도 디스크립터가 유지되고 인자가 제대로 전달됐는지 확인한다.
void
exectest(char *s)
{
  int fd, xstatus, pid;
  char *echoargv[] = {"echo", "OK", 0};
  char buf[3];

  unlink("echo-ok");
  pid = fork();
  if (pid < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }
  if (pid == 0) {
    int errfd = dup(1);
    if (errfd < 0) {
      printf("%s: dup failed\n", s);
      exit(1);
    }
    close(1);
    fd = open("echo-ok", O_CREATE | O_WRONLY);
    if (fd < 0) {
      fprintf(errfd, "%s: create failed\n", s);
      exit(1);
    }
    if (fd != 1) {
      fprintf(errfd, "%s: wrong fd\n", s);
      exit(1);
    }
    if (exec("echo", echoargv) < 0) {
      fprintf(errfd, "%s: exec echo failed\n", s);
      exit(1);
    }
    // exec가 성공하면 자식은 echo로 교체되므로 여기에 도달하지 않는다.
  }
  if (wait(&xstatus) != pid) {
    printf("%s: wait failed!\n", s);
  }
  if (xstatus != 0) {
    printf("%s: nonzero wait status %d\n", s, xstatus);
    exit(1);
  }

  fd = open("echo-ok", O_RDONLY);
  if (fd < 0) {
    printf("%s: open failed\n", s);
    exit(1);
  }
  if (read(fd, buf, 2) != 2) {
    printf("%s: read failed\n", s);
    exit(1);
  }
  unlink("echo-ok");
  if (buf[0] == 'O' && buf[1] == 'K')
    exit(0);
  else {
    printf("%s: wrong output\n", s);
    exit(1);
  }
}

// 길이 0인 파이프 읽기는 기다리지 않고 0을 반환해야 한다.
// 목적지와 파이프 내용도 그대로여야 한다.
static void
pipezeroread(char *s)
{
  int fds[2];
  char c = 'z';

  if (pipe(fds) < 0) {
    printf("%s: pipe failed\n", s);
    exit(1);
  }
  // 쓰기 끝을 열어 두어 빈 파이프에서 EOF 때문에 즉시 반환하는 경우를 배제한다.
  if (read(fds[0], &c, 0) != 0 || c != 'z') {
    printf("%s: zero-length read on empty pipe failed\n", s);
    exit(1);
  }
  // 한 바이트를 넣고 길이 0으로 읽은 뒤에도 같은 바이트가 남아 있어야 한다.
  if (write(fds[1], "x", 1) != 1 || read(fds[0], &c, 0) != 0 || c != 'z' ||
      read(fds[0], &c, 1) != 1 || c != 'x') {
    printf("%s: zero-length read consumed data\n", s);
    exit(1);
  }
  close(fds[0]);
  close(fds[1]);
}

// 읽기 검사와 제한 시간을 재는 자식을 함께 실행한다.
// 타이머가 먼저 끝나면 읽기가 멈춘 것이다.
void
pipezero(char *s)
{
  int reader, timer, pid, status;

  if ((reader = fork()) < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }
  if (reader == 0) {
    pipezeroread(s);
    exit(0);
  }
  if ((timer = fork()) < 0) {
    kill(reader);
    wait(0);
    printf("%s: fork failed\n", s);
    exit(1);
  }
  if (timer == 0) {
    pause(50);
    exit(0);
  }

  // 읽기가 무기한 대기하더라도 남은 자식을 끝내고 두 자식 모두 회수한다.
  pid = wait(&status);
  if (pid == timer) {
    kill(reader);
    wait(0);
    printf("%s: zero-length read timed out\n", s);
    exit(1);
  }
  kill(timer);
  wait(0);
  if (pid != reader || status != 0)
    exit(1);
}

// fork로 파이프를 공유하고 서로 다른 크기로 쓰고 읽어도 바이트
// 순서와 총량이 유지되는지 본다.

void
pipe1(char *s)
{
  int fds[2], pid, xstatus;
  int seq, i, n, cc, total;
  enum { N = 5, SZ = 1033 };

  if (pipe(fds) != 0) {
    printf("%s: pipe() failed\n", s);
    exit(1);
  }
  pid = fork();
  seq = 0;
  if (pid == 0) {
    close(fds[0]);
    for (n = 0; n < N; n++) {
      for (i = 0; i < SZ; i++)
        buf[i] = seq++;
      if (write(fds[1], buf, SZ) != SZ) {
        printf("%s: pipe1 oops 1\n", s);
        exit(1);
      }
    }
    exit(0);
  } else if (pid > 0) {
    close(fds[1]);
    total = 0;
    cc = 1;
    while ((n = read(fds[0], buf, cc)) > 0) {
      for (i = 0; i < n; i++) {
        if ((buf[i] & 0xff) != (seq++ & 0xff)) {
          printf("%s: pipe1 oops 2\n", s);
          return;
        }
      }
      total += n;
      cc = cc * 2;
      if (cc > sizeof(buf))
        cc = sizeof(buf);
    }
    if (total != N * SZ) {
      printf("%s: pipe1 oops 3 total %d\n", s, total);
      exit(1);
    }
    close(fds[0]);
    wait(&xstatus);
    exit(xstatus);
  } else {
    printf("%s: fork() failed\n", s);
    exit(1);
  }
}

// kill로 종료된 자식의 상태가 wait를 통해 -1로 전달되는지 확인한다.
void
killstatus(char *s)
{
  int xst;

  for (int i = 0; i < 100; i++) {
    int pid1 = fork();
    if (pid1 < 0) {
      printf("%s: fork failed\n", s);
      exit(1);
    }
    if (pid1 == 0) {
      while (1) {
        getpid();
      }
      exit(0);
    }
    pause(1);
    kill(pid1);
    wait(&xst);
    if (xst != -1) {
      printf("%s: status should be -1\n", s);
      exit(1);
    }
  }
  exit(0);
}

// PID 0에 대한 kill이 비어 있는 프로세스 칸에 종료 표시를 남기면 안 된다.
void
killzero(char *s)
{
  int pid, xst;

  kill(0);

  pid = fork();
  if (pid < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }
  if (pid == 0) {
    exit(7);
  }
  if (wait(&xst) != pid) {
    printf("%s: wait wrong pid\n", s);
    exit(1);
  }
  if (xst != 7) {
    printf("%s: child exited with status %d, expected 7\n", s, xst);
    exit(1);
  }
  exit(0);
}

// 바쁜 반복문이 CPU를 차지해도 선점 덕분에 다른
// 자식이 파이프에 쓸 수 있어야 한다.
// 이 상황을 만들려면 CPU를 두 개 이하로 설정하는 것이 좋다.
void
preempt(char *s)
{
  int pid1, pid2, pid3;
  int pfds[2];

  pid1 = fork();
  if (pid1 < 0) {
    printf("%s: fork failed", s);
    exit(1);
  }
  if (pid1 == 0)
    for (;;)
      ;

  pid2 = fork();
  if (pid2 < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }
  if (pid2 == 0)
    for (;;)
      ;

  pipe(pfds);
  pid3 = fork();
  if (pid3 < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }
  if (pid3 == 0) {
    close(pfds[0]);
    if (write(pfds[1], "x", 1) != 1)
      printf("%s: preempt write error", s);
    close(pfds[1]);
    for (;;)
      ;
  }

  close(pfds[1]);
  if (read(pfds[0], buf, sizeof(buf)) != 1) {
    printf("%s: preempt read error", s);
    return;
  }
  close(pfds[0]);
  printf("kill... ");
  kill(pid1);
  kill(pid2);
  kill(pid3);
  printf("wait... ");
  wait(0);
  wait(0);
  wait(0);
}

// 자식의 exit와 부모의 wait가 어느 순서로 실행돼도 PID와
// 종료 상태를 정확히 회수해야 한다.
void
exitwait(char *s)
{
  int i, pid;

  for (i = 0; i < 100; i++) {
    pid = fork();
    if (pid < 0) {
      printf("%s: fork failed\n", s);
      exit(1);
    }
    if (pid) {
      int xstate;
      if (wait(&xstate) != pid) {
        printf("%s: wait wrong pid\n", s);
        exit(1);
      }
      if (i != xstate) {
        printf("%s: wait wrong exit status\n", s);
        exit(1);
      }
    } else {
      exit(i);
    }
  }
}

// 아직 살아 있는 자식을 두고 부모가 종료할 때 init으로 부모
// 관계를 옮기는 과정의 경쟁을 검사한다.
void
reparent(char *s)
{
  int master_pid = getpid();
  for (int i = 0; i < 200; i++) {
    int pid = fork();
    if (pid < 0) {
      printf("%s: fork failed\n", s);
      exit(1);
    }
    if (pid) {
      if (wait(0) != pid) {
        printf("%s: wait wrong pid\n", s);
        exit(1);
      }
    } else {
      int pid2 = fork();
      if (pid2 < 0) {
        kill(master_pid);
        exit(1);
      }
      exit(0);
    }
  }
  exit(0);
}

// 두 자식이 거의 동시에 종료해도 부모가 각각 한 번씩 회수할 수 있는지 확인한다.
void
twochildren(char *s)
{
  for (int i = 0; i < 1000; i++) {
    int pid1 = fork();
    if (pid1 < 0) {
      printf("%s: fork failed\n", s);
      exit(1);
    }
    if (pid1 == 0) {
      exit(0);
    } else {
      int pid2 = fork();
      if (pid2 < 0) {
        printf("%s: fork failed\n", s);
        exit(1);
      }
      if (pid2 == 0) {
        exit(0);
      } else {
        wait(0);
        wait(0);
      }
    }
  }
}

// 여러 프로세스가 동시에 fork와 wait를 반복해
// 프로세스 테이블의 잠금 오류를 찾는다.
void
forkfork(char *s)
{
  enum { N = 2 };

  for (int i = 0; i < N; i++) {
    int pid = fork();
    if (pid < 0) {
      printf("%s: fork failed", s);
      exit(1);
    }
    if (pid == 0) {
      for (int j = 0; j < 200; j++) {
        int pid1 = fork();
        if (pid1 < 0) {
          exit(1);
        }
        if (pid1 == 0) {
          exit(0);
        }
        wait(0);
      }
      exit(0);
    }
  }

  int xstatus;
  for (int i = 0; i < N; i++) {
    wait(&xstatus);
    if (xstatus != 0) {
      printf("%s: fork in child failed", s);
      exit(1);
    }
  }
}

// 자식과 그 자손이 계속 fork한다.
// 자원 부족이나 시간 제한에 이르면 stopforking 파일을 만들어
// 모든 프로세스에 반복을 끝내라고 알린다.
void
forkforkfork(char *s)
{
  unlink("stopforking");

  int pid = fork();
  if (pid < 0) {
    printf("%s: fork failed", s);
    exit(1);
  }
  if (pid == 0) {
    while (1) {
      int fd = open("stopforking", 0);
      if (fd >= 0) {
        exit(0);
      }
      if (fork() < 0) {
        close(open("stopforking", O_CREATE | O_RDWR));
      }
    }

    exit(0);
  }

  pause(20); // 약 2초 뒤 생성 중단을 요청한다.
  close(open("stopforking", O_CREATE | O_RDWR));
  wait(0);
  pause(10); // 남은 자손에게 약 1초의 정리 시간을 준다.
}

// 여러 세대가 잇달아 종료해도 부모 변경과 init의 wait가
// 교착 상태에 빠지지 않아야 한다.
// 과거에는 부모가 바뀌면서 획득한 잠금과 해제한 잠금이 달라지는 문제도 있었다.
void
reparent2(char *s)
{
  for (int i = 0; i < 800; i++) {
    int pid1 = fork();
    if (pid1 < 0) {
      printf("fork failed\n");
      exit(1);
    }
    if (pid1 == 0) {
      fork();
      fork();
      exit(0);
    }
    wait(0);
  }

  exit(0);
}

// 메모리를 소진할 때까지 할당하고 모두 해제한 뒤
// 다시 할당할 수 있는지 확인한다.
void
mem(char *s)
{
  void *m1, *m2;
  int pid;

  if ((pid = fork()) == 0) {
    m1 = 0;
    while ((m2 = malloc(10001)) != 0) {
      *(char **)m2 = m1;
      m1 = m2;
    }
    while (m1) {
      m2 = *(char **)m1;
      free(m1);
      m1 = m2;
    }
    m1 = malloc(1024 * 20);
    if (m1 == 0) {
      printf("%s: couldn't allocate mem?!!\n", s);
      exit(1);
    }
    free(m1);
    exit(0);
  } else {
    int xstatus;
    wait(&xstatus);
    if (xstatus == -1) {
      // 지연 할당 실습에서는 페이지 폴트로 자식이 종료될
      // 수도 있어 이 결과도 허용한다.
      exit(0);
    }
    exit(xstatus);
  }
}

// 파일 시스템의 동시 접근과 경계 조건 검사

// fork로 공유한 파일에 부모와 자식이 서로 다른 문자를 쓴다.
// 각 문자의 개수로 오프셋이 공유되고 쓰기가 서로를 덮어쓰지 않았는지 확인한다.
void
sharedfd(char *s)
{
  int fd, pid, i, n, nc, np;
  enum { N = 1000, SZ = 10 };
  char buf[SZ];

  unlink("sharedfd");
  fd = open("sharedfd", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("%s: cannot open sharedfd for writing", s);
    exit(1);
  }
  pid = fork();
  memset(buf, pid == 0 ? 'c' : 'p', sizeof(buf));
  for (i = 0; i < N; i++) {
    if (write(fd, buf, sizeof(buf)) != sizeof(buf)) {
      printf("%s: write sharedfd failed\n", s);
      exit(1);
    }
  }
  if (pid == 0) {
    exit(0);
  } else {
    int xstatus;
    wait(&xstatus);
    if (xstatus != 0)
      exit(xstatus);
  }

  close(fd);
  fd = open("sharedfd", 0);
  if (fd < 0) {
    printf("%s: cannot open sharedfd for reading\n", s);
    exit(1);
  }
  nc = np = 0;
  while ((n = read(fd, buf, sizeof(buf))) > 0) {
    for (i = 0; i < sizeof(buf); i++) {
      if (buf[i] == 'c')
        nc++;
      if (buf[i] == 'p')
        np++;
    }
  }
  close(fd);
  unlink("sharedfd");
  if (nc == N * SZ && np == N * SZ) {
    exit(0);
  } else {
    printf("%s: nc/np test fails\n", s);
    exit(1);
  }
}

// 네 프로세스가 서로 다른 파일에 동시에 쓴다.
// 각 파일의 고유한 값으로 블록 할당이 겹쳤는지 확인한다.
void
fourfiles(char *s)
{
  int fd, pid, i, j, n, total, pi;
  char *names[] = {"f0", "f1", "f2", "f3"};
  char *fname;
  enum { N = 12, NCHILD = 4, SZ = 500 };

  for (pi = 0; pi < NCHILD; pi++) {
    fname = names[pi];
    unlink(fname);

    pid = fork();
    if (pid < 0) {
      printf("%s: fork failed\n", s);
      exit(1);
    }

    if (pid == 0) {
      fd = open(fname, O_CREATE | O_RDWR);
      if (fd < 0) {
        printf("%s: create failed\n", s);
        exit(1);
      }

      memset(buf, '0' + pi, SZ);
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
  for (pi = 0; pi < NCHILD; pi++) {
    wait(&xstatus);
    if (xstatus != 0)
      exit(xstatus);
  }

  for (i = 0; i < NCHILD; i++) {
    fname = names[i];
    fd = open(fname, 0);
    total = 0;
    while ((n = read(fd, buf, sizeof(buf))) > 0) {
      for (j = 0; j < n; j++) {
        if (buf[j] != '0' + i) {
          printf("%s: wrong char\n", s);
          exit(1);
        }
      }
      total += n;
    }
    close(fd);
    if (total != N * SZ) {
      printf("wrong length %d\n", total);
      exit(1);
    }
    unlink(fname);
  }
}

// 네 프로세스가 같은 디렉터리에서 서로 다른 이름을 만들고 지운 뒤
// 남은 항목을 확인한다.
void
createdelete(char *s)
{
  enum { N = 20, NCHILD = 4 };
  int pid, i, fd, pi;
  char name[32];

  for (pi = 0; pi < NCHILD; pi++) {
    pid = fork();
    if (pid < 0) {
      printf("%s: fork failed\n", s);
      exit(1);
    }

    if (pid == 0) {
      name[0] = 'p' + pi;
      name[2] = '\0';
      for (i = 0; i < N; i++) {
        name[1] = '0' + i;
        fd = open(name, O_CREATE | O_RDWR);
        if (fd < 0) {
          printf("%s: create failed\n", s);
          exit(1);
        }
        close(fd);
        if (i > 0 && (i % 2) == 0) {
          name[1] = '0' + (i / 2);
          if (unlink(name) < 0) {
            printf("%s: unlink failed\n", s);
            exit(1);
          }
        }
      }
      exit(0);
    }
  }

  int xstatus;
  for (pi = 0; pi < NCHILD; pi++) {
    wait(&xstatus);
    if (xstatus != 0)
      exit(1);
  }

  name[0] = name[1] = name[2] = 0;
  for (i = 0; i < N; i++) {
    for (pi = 0; pi < NCHILD; pi++) {
      name[0] = 'p' + pi;
      name[1] = '0' + i;
      fd = open(name, 0);
      if ((i == 0 || i >= N / 2) && fd < 0) {
        printf("%s: oops createdelete %s didn't exist\n", s, name);
        exit(1);
      } else if ((i >= 1 && i < N / 2) && fd >= 0) {
        printf("%s: oops createdelete %s did exist\n", s, name);
        exit(1);
      }
      if (fd >= 0)
        close(fd);
    }
  }

  for (i = 0; i < N; i++) {
    for (pi = 0; pi < NCHILD; pi++) {
      name[0] = 'p' + pi;
      name[1] = '0' + i;
      unlink(name);
    }
  }
}

// 파일 이름을 지우고 같은 이름으로 새 파일을 만들어도 기존
// 디스크립터는 예전 파일에 접근해야 한다.
void
unlinkread(char *s)
{
  enum { SZ = 5 };
  int fd, fd1;

  fd = open("unlinkread", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("%s: create unlinkread failed\n", s);
    exit(1);
  }
  write(fd, "hello", SZ);
  close(fd);

  fd = open("unlinkread", O_RDWR);
  if (fd < 0) {
    printf("%s: open unlinkread failed\n", s);
    exit(1);
  }
  if (unlink("unlinkread") != 0) {
    printf("%s: unlink unlinkread failed\n", s);
    exit(1);
  }

  fd1 = open("unlinkread", O_CREATE | O_RDWR);
  write(fd1, "yyy", 3);
  close(fd1);

  if (read(fd, buf, sizeof(buf)) != SZ) {
    printf("%s: unlinkread read failed", s);
    exit(1);
  }
  if (buf[0] != 'h') {
    printf("%s: unlinkread wrong data\n", s);
    exit(1);
  }
  if (write(fd, buf, 10) != 10) {
    printf("%s: unlinkread write failed\n", s);
    exit(1);
  }
  close(fd);
  unlink("unlinkread");
}

// 하드 링크를 만든 뒤 원래 이름을 지워도 다른 이름으로
// 같은 내용을 읽을 수 있어야 한다.
void
linktest(char *s)
{
  enum { SZ = 5 };
  int fd;

  unlink("lf1");
  unlink("lf2");

  fd = open("lf1", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("%s: create lf1 failed\n", s);
    exit(1);
  }
  if (write(fd, "hello", SZ) != SZ) {
    printf("%s: write lf1 failed\n", s);
    exit(1);
  }
  close(fd);

  if (link("lf1", "lf2") < 0) {
    printf("%s: link lf1 lf2 failed\n", s);
    exit(1);
  }
  unlink("lf1");

  if (open("lf1", 0) >= 0) {
    printf("%s: unlinked lf1 but it is still there!\n", s);
    exit(1);
  }

  fd = open("lf2", 0);
  if (fd < 0) {
    printf("%s: open lf2 failed\n", s);
    exit(1);
  }
  if (read(fd, buf, sizeof(buf)) != SZ) {
    printf("%s: read lf2 failed\n", s);
    exit(1);
  }
  close(fd);

  if (link("lf2", "lf2") >= 0) {
    printf("%s: link lf2 lf2 succeeded! oops\n", s);
    exit(1);
  }

  unlink("lf2");
  if (link("lf2", "lf1") >= 0) {
    printf("%s: link non-existent succeeded! oops\n", s);
    exit(1);
  }

  if (link(".", "lf1") >= 0) {
    printf("%s: link . lf1 succeeded! oops\n", s);
    exit(1);
  }
}

// 같은 이름에 대한 생성, 링크, 삭제가 겹쳐도 디렉터리에
// 중복 항목이 남지 않는지 확인한다.
void
concreate(char *s)
{
  enum { N = 40 };
  char file[3];
  int i, pid, n, fd;
  char fa[N];
  struct {
    ushort inum;
    char name[DIRSIZ];
  } de;

  file[0] = 'C';
  file[2] = '\0';
  for (i = 0; i < N; i++) {
    file[1] = '0' + i;
    unlink(file);
    pid = fork();
    if (pid && (i % 3) == 1) {
      link("C0", file);
    } else if (pid == 0 && (i % 5) == 1) {
      link("C0", file);
    } else {
      fd = open(file, O_CREATE | O_RDWR);
      if (fd < 0) {
        printf("concreate create %s failed\n", file);
        exit(1);
      }
      close(fd);
    }
    if (pid == 0) {
      exit(0);
    } else {
      int xstatus;
      wait(&xstatus);
      if (xstatus != 0)
        exit(1);
    }
  }

  memset(fa, 0, sizeof(fa));
  fd = open(".", 0);
  n = 0;
  while (read(fd, &de, sizeof(de)) > 0) {
    if (de.inum == 0)
      continue;
    if (de.name[0] == 'C' && de.name[2] == '\0') {
      i = de.name[1] - '0';
      if (i < 0 || i >= sizeof(fa)) {
        printf("%s: concreate weird file %s\n", s, de.name);
        exit(1);
      }
      if (fa[i]) {
        printf("%s: concreate duplicate file %s\n", s, de.name);
        exit(1);
      }
      fa[i] = 1;
      n++;
    }
  }
  close(fd);

  if (n != N) {
    printf("%s: concreate not enough files in directory listing\n", s);
    exit(1);
  }

  for (i = 0; i < N; i++) {
    file[1] = '0' + i;
    pid = fork();
    if (pid < 0) {
      printf("%s: fork failed\n", s);
      exit(1);
    }
    if (((i % 3) == 0 && pid == 0) || ((i % 3) == 1 && pid != 0)) {
      close(open(file, 0));
      close(open(file, 0));
      close(open(file, 0));
      close(open(file, 0));
      close(open(file, 0));
      close(open(file, 0));
    } else {
      unlink(file);
      unlink(file);
      unlink(file);
      unlink(file);
      unlink(file);
      unlink(file);
    }
    if (pid == 0)
      exit(0);
    else
      wait(0);
  }
}

// 두 프로세스가 생성, 링크, 삭제를 서로 다른 순서로 반복해
// 잠금 순서에 따른 교착 상태를 검사한다.
void
linkunlink(char *s)
{
  int pid, i;

  unlink("x");
  pid = fork();
  if (pid < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }

  unsigned int x = (pid ? 1 : 97);
  for (i = 0; i < 100; i++) {
    x = x * 1103515245 + 12345;
    if ((x % 3) == 0) {
      close(open("x", O_RDWR | O_CREATE));
    } else if ((x % 3) == 1) {
      link("cat", "x");
    } else {
      unlink("x");
    }
  }

  if (pid)
    wait(0);
  else
    exit(0);
}

// 중첩된 디렉터리를 만들어 .. 경로와 하드 링크를 검사하고
// 잘못된 생성·삭제 요청이 거부되는지 본다.
void
subdir(char *s)
{
  int fd, cc;

  unlink("ff");
  if (mkdir("dd") != 0) {
    printf("%s: mkdir dd failed\n", s);
    exit(1);
  }

  fd = open("dd/ff", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("%s: create dd/ff failed\n", s);
    exit(1);
  }
  write(fd, "ff", 2);
  close(fd);

  if (unlink("dd") >= 0) {
    printf("%s: unlink dd (non-empty dir) succeeded!\n", s);
    exit(1);
  }

  if (mkdir("/dd/dd") != 0) {
    printf("%s: subdir mkdir dd/dd failed\n", s);
    exit(1);
  }

  fd = open("dd/dd/ff", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("%s: create dd/dd/ff failed\n", s);
    exit(1);
  }
  write(fd, "FF", 2);
  close(fd);

  fd = open("dd/dd/../ff", 0);
  if (fd < 0) {
    printf("%s: open dd/dd/../ff failed\n", s);
    exit(1);
  }
  cc = read(fd, buf, sizeof(buf));
  if (cc != 2 || buf[0] != 'f') {
    printf("%s: dd/dd/../ff wrong content\n", s);
    exit(1);
  }
  close(fd);

  if (link("dd/dd/ff", "dd/dd/ffff") != 0) {
    printf("%s: link dd/dd/ff dd/dd/ffff failed\n", s);
    exit(1);
  }

  if (unlink("dd/dd/ff") != 0) {
    printf("%s: unlink dd/dd/ff failed\n", s);
    exit(1);
  }
  if (open("dd/dd/ff", O_RDONLY) >= 0) {
    printf("%s: open (unlinked) dd/dd/ff succeeded\n", s);
    exit(1);
  }

  if (chdir("dd") != 0) {
    printf("%s: chdir dd failed\n", s);
    exit(1);
  }
  if (chdir("dd/../../dd") != 0) {
    printf("%s: chdir dd/../../dd failed\n", s);
    exit(1);
  }
  if (chdir("dd/../../../dd") != 0) {
    printf("%s: chdir dd/../../../dd failed\n", s);
    exit(1);
  }
  if (chdir("./..") != 0) {
    printf("%s: chdir ./.. failed\n", s);
    exit(1);
  }

  fd = open("dd/dd/ffff", 0);
  if (fd < 0) {
    printf("%s: open dd/dd/ffff failed\n", s);
    exit(1);
  }
  if (read(fd, buf, sizeof(buf)) != 2) {
    printf("%s: read dd/dd/ffff wrong len\n", s);
    exit(1);
  }
  close(fd);

  if (open("dd/dd/ff", O_RDONLY) >= 0) {
    printf("%s: open (unlinked) dd/dd/ff succeeded!\n", s);
    exit(1);
  }

  if (open("dd/ff/ff", O_CREATE | O_RDWR) >= 0) {
    printf("%s: create dd/ff/ff succeeded!\n", s);
    exit(1);
  }
  if (open("dd/xx/ff", O_CREATE | O_RDWR) >= 0) {
    printf("%s: create dd/xx/ff succeeded!\n", s);
    exit(1);
  }
  if (open("dd", O_CREATE) >= 0) {
    printf("%s: create dd succeeded!\n", s);
    exit(1);
  }
  if (open("dd", O_RDWR) >= 0) {
    printf("%s: open dd rdwr succeeded!\n", s);
    exit(1);
  }
  if (open("dd", O_WRONLY) >= 0) {
    printf("%s: open dd wronly succeeded!\n", s);
    exit(1);
  }
  if (link("dd/ff/ff", "dd/dd/xx") == 0) {
    printf("%s: link dd/ff/ff dd/dd/xx succeeded!\n", s);
    exit(1);
  }
  if (link("dd/xx/ff", "dd/dd/xx") == 0) {
    printf("%s: link dd/xx/ff dd/dd/xx succeeded!\n", s);
    exit(1);
  }
  if (link("dd/ff", "dd/dd/ffff") == 0) {
    printf("%s: link dd/ff dd/dd/ffff succeeded!\n", s);
    exit(1);
  }
  if (mkdir("dd/ff/ff") == 0) {
    printf("%s: mkdir dd/ff/ff succeeded!\n", s);
    exit(1);
  }
  if (mkdir("dd/xx/ff") == 0) {
    printf("%s: mkdir dd/xx/ff succeeded!\n", s);
    exit(1);
  }
  if (mkdir("dd/dd/ffff") == 0) {
    printf("%s: mkdir dd/dd/ffff succeeded!\n", s);
    exit(1);
  }
  if (unlink("dd/xx/ff") == 0) {
    printf("%s: unlink dd/xx/ff succeeded!\n", s);
    exit(1);
  }
  if (unlink("dd/ff/ff") == 0) {
    printf("%s: unlink dd/ff/ff succeeded!\n", s);
    exit(1);
  }
  if (chdir("dd/ff") == 0) {
    printf("%s: chdir dd/ff succeeded!\n", s);
    exit(1);
  }
  if (chdir("dd/xx") == 0) {
    printf("%s: chdir dd/xx succeeded!\n", s);
    exit(1);
  }

  if (unlink("dd/dd/ffff") != 0) {
    printf("%s: unlink dd/dd/ff failed\n", s);
    exit(1);
  }
  if (unlink("dd/ff") != 0) {
    printf("%s: unlink dd/ff failed\n", s);
    exit(1);
  }
  if (unlink("dd") == 0) {
    printf("%s: unlink non-empty dd succeeded!\n", s);
    exit(1);
  }
  if (unlink("dd/dd") < 0) {
    printf("%s: unlink dd/dd failed\n", s);
    exit(1);
  }
  if (unlink("dd") < 0) {
    printf("%s: unlink dd failed\n", s);
    exit(1);
  }
}

// 한 연산에 예약한 로그 크기보다 큰 쓰기도 내부에서
// 나누어 끝까지 처리해야 한다.
void
bigwrite(char *s)
{
  int fd, sz;

  unlink("bigwrite");
  for (sz = 499; sz < (MAXOPBLOCKS + 2) * BSIZE; sz += 471) {
    fd = open("bigwrite", O_CREATE | O_RDWR);
    if (fd < 0) {
      printf("%s: cannot create bigwrite\n", s);
      exit(1);
    }
    int i;
    for (i = 0; i < 2; i++) {
      int cc = write(fd, buf, sz);
      if (cc != sz) {
        printf("%s: write(%d) ret %d\n", s, sz, cc);
        exit(1);
      }
    }
    close(fd);
    unlink("bigwrite");
  }
}

// 쓸 때와 다른 크기로 파일을 다시 읽어 블록 경계에
// 걸친 데이터와 파일 끝을 확인한다.
void
bigfile(char *s)
{
  enum { N = 20, SZ = 600 };
  int fd, i, total, cc;

  unlink("bigfile.dat");
  fd = open("bigfile.dat", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("%s: cannot create bigfile", s);
    exit(1);
  }
  for (i = 0; i < N; i++) {
    memset(buf, i, SZ);
    if (write(fd, buf, SZ) != SZ) {
      printf("%s: write bigfile failed\n", s);
      exit(1);
    }
  }
  close(fd);

  fd = open("bigfile.dat", 0);
  if (fd < 0) {
    printf("%s: cannot open bigfile\n", s);
    exit(1);
  }
  total = 0;
  for (i = 0;; i++) {
    cc = read(fd, buf, SZ / 2);
    if (cc < 0) {
      printf("%s: read bigfile failed\n", s);
      exit(1);
    }
    if (cc == 0)
      break;
    if (cc != SZ / 2) {
      printf("%s: short read bigfile\n", s);
      exit(1);
    }
    if (buf[0] != i / 2 || buf[SZ / 2 - 1] != i / 2) {
      printf("%s: read bigfile wrong data\n", s);
      exit(1);
    }
    total += cc;
  }
  close(fd);
  if (total != N * SZ) {
    printf("%s: read bigfile wrong total\n", s);
    exit(1);
  }
  unlink("bigfile.dat");
}

// 14바이트를 넘는 이름이 앞 14바이트만 같은 이름과 어떻게 비교되는지 확인한다.
void
fourteen(char *s)
{
  int fd;

  // 디렉터리 항목의 이름 필드 DIRSIZ는 14바이트다.

  if (mkdir("12345678901234") != 0) {
    printf("%s: mkdir 12345678901234 failed\n", s);
    exit(1);
  }
  if (mkdir("12345678901234/123456789012345") != 0) {
    printf("%s: mkdir 12345678901234/123456789012345 failed\n", s);
    exit(1);
  }
  fd = open("123456789012345/123456789012345/123456789012345", O_CREATE);
  if (fd < 0) {
    printf(
      "%s: create 123456789012345/123456789012345/123456789012345 failed\n", s);
    exit(1);
  }
  close(fd);
  fd = open("12345678901234/12345678901234/12345678901234", 0);
  if (fd < 0) {
    printf("%s: open 12345678901234/12345678901234/12345678901234 failed\n", s);
    exit(1);
  }
  close(fd);

  if (mkdir("12345678901234/12345678901234") == 0) {
    printf("%s: mkdir 12345678901234/12345678901234 succeeded!\n", s);
    exit(1);
  }
  if (mkdir("123456789012345/12345678901234") == 0) {
    printf("%s: mkdir 12345678901234/123456789012345 succeeded!\n", s);
    exit(1);
  }

  // 가장 안쪽 이름부터 지워 디렉터리를 비운다.
  unlink("123456789012345/12345678901234");
  unlink("12345678901234/12345678901234");
  unlink("12345678901234/12345678901234/12345678901234");
  unlink("123456789012345/123456789012345/123456789012345");
  unlink("12345678901234/123456789012345");
  unlink("12345678901234");
}

// 상대 경로에 들어 있는 경우까지 포함해 .과 ..의 삭제가 거부돼야 한다.
void
rmdot(char *s)
{
  if (mkdir("dots") != 0) {
    printf("%s: mkdir dots failed\n", s);
    exit(1);
  }
  if (chdir("dots") != 0) {
    printf("%s: chdir dots failed\n", s);
    exit(1);
  }
  if (unlink(".") == 0) {
    printf("%s: rm . worked!\n", s);
    exit(1);
  }
  if (unlink("..") == 0) {
    printf("%s: rm .. worked!\n", s);
    exit(1);
  }
  if (chdir("/") != 0) {
    printf("%s: chdir / failed\n", s);
    exit(1);
  }
  if (unlink("dots/.") == 0) {
    printf("%s: unlink dots/. worked!\n", s);
    exit(1);
  }
  if (unlink("dots/..") == 0) {
    printf("%s: unlink dots/.. worked!\n", s);
    exit(1);
  }
  if (unlink("dots") != 0) {
    printf("%s: unlink dots failed!\n", s);
    exit(1);
  }
}

// 일반 파일을 디렉터리처럼 탐색하거나 디렉터리에 파일처럼
// 쓰는 요청은 실패해야 한다.
void
dirfile(char *s)
{
  int fd;

  fd = open("dirfile", O_CREATE);
  if (fd < 0) {
    printf("%s: create dirfile failed\n", s);
    exit(1);
  }
  close(fd);
  if (chdir("dirfile") == 0) {
    printf("%s: chdir dirfile succeeded!\n", s);
    exit(1);
  }
  fd = open("dirfile/xx", 0);
  if (fd >= 0) {
    printf("%s: create dirfile/xx succeeded!\n", s);
    exit(1);
  }
  fd = open("dirfile/xx", O_CREATE);
  if (fd >= 0) {
    printf("%s: create dirfile/xx succeeded!\n", s);
    exit(1);
  }
  if (mkdir("dirfile/xx") == 0) {
    printf("%s: mkdir dirfile/xx succeeded!\n", s);
    exit(1);
  }
  if (unlink("dirfile/xx") == 0) {
    printf("%s: unlink dirfile/xx succeeded!\n", s);
    exit(1);
  }
  if (link("README", "dirfile/xx") == 0) {
    printf("%s: link to dirfile/xx succeeded!\n", s);
    exit(1);
  }
  if (unlink("dirfile") != 0) {
    printf("%s: unlink dirfile failed!\n", s);
    exit(1);
  }

  fd = open(".", O_RDWR);
  if (fd >= 0) {
    printf("%s: open . for writing succeeded!\n", s);
    exit(1);
  }
  fd = open(".", 0);
  if (write(fd, "x", 1) > 0) {
    printf("%s: write . succeeded!\n", s);
    exit(1);
  }
  close(fd);
}

// 빈 경로와 실패하는 경로 탐색을 반복한다.
// 참조를 놓치면 메모리의 아이노드 칸이 고갈된다.
void
iref(char *s)
{
  int i, fd;

  for (i = 0; i < NINODE + 1; i++) {
    if (mkdir("irefd") != 0) {
      printf("%s: mkdir irefd failed\n", s);
      exit(1);
    }
    if (chdir("irefd") != 0) {
      printf("%s: chdir irefd failed\n", s);
      exit(1);
    }

    mkdir("");
    link("README", "");
    fd = open("", O_CREATE);
    if (fd >= 0)
      close(fd);
    fd = open("xx", O_CREATE);
    if (fd >= 0)
      close(fd);
    unlink("xx");
  }

  // 작업 디렉터리를 한 단계씩 거슬러 올라가며 만든 항목을 지운다.
  for (i = 0; i < NINODE + 1; i++) {
    chdir("..");
    unlink("irefd");
  }

  chdir("/");
}

// 더 이상 fork할 자원이 없을 때 오류를 반환하고
// 기존 자식은 모두 회수할 수 있어야 한다.
// 작은 forktest와 달리 usertests 자체의 메모리
// 사용량도 자식 수를 제한할 수 있다.
void
forktest(char *s)
{
  enum { N = 1000 };
  int n, pid;

  for (n = 0; n < N; n++) {
    pid = fork();
    if (pid < 0)
      break;
    if (pid == 0)
      exit(0);
  }

  if (n == 0) {
    printf("%s: no fork at all!\n", s);
    exit(1);
  }

  if (n == N) {
    printf("%s: fork claimed to work 1000 times!\n", s);
    exit(1);
  }

  for (; n > 0; n--) {
    if (wait(0) < 0) {
      printf("%s: wait stopped early\n", s);
      exit(1);
    }
  }

  if (wait(0) != -1) {
    printf("%s: wait got too many\n", s);
    exit(1);
  }
}

// 과도한 확장 요청의 실패 처리와 한 바이트 단위의 힙 끝 주소 변화를 검사한다.
void
sbrkbasic(char *s)
{
  enum { TOOMUCH = 1024 * 1024 * 1024 };
  int i, pid, xstatus;
  char *c, *a, *b;

  // 사용 가능한 메모리보다 큰 요청이 올바른 실패 값으로 돌아오는지 확인한다.
  pid = fork();
  if (pid < 0) {
    printf("fork failed in sbrkbasic\n");
    exit(1);
  }
  if (pid == 0) {
    a = sbrk(TOOMUCH);
    if (a == (char *)SBRK_ERROR) {
      // 할당 단계에서 실패해도 예상한 결과다.
      exit(0);
    }

    for (b = a; b < a + TOOMUCH; b += PGSIZE) {
      *b = 99;
    }

    // 즉시 할당이면 요청이 거부되고, 지연 할당이면
    // 실제 접근 중 자식이 종료돼야 한다.
    // 전체를 쓴 뒤 여기까지 왔다면 두 경우 모두에 해당하지 않는다.
    exit(1);
  }

  wait(&xstatus);
  if (xstatus == 1) {
    printf("%s: too much memory allocated!\n", s);
    exit(1);
  }

  // 한 페이지보다 작은 1바이트 단위로 늘려도 직전의 힙 끝 주소를 반환해야 한다.
  a = sbrk(0);
  for (i = 0; i < 5000; i++) {
    b = sbrk(1);
    if (b != a) {
      printf("%s: sbrk test failed %d %p %p\n", s, i, a, b);
      exit(1);
    }
    *b = 1;
    a = b + 1;
  }
  pid = fork();
  if (pid < 0) {
    printf("%s: sbrk test fork failed\n", s);
    exit(1);
  }
  c = sbrk(1);
  c = sbrk(1);
  if (c != a + 1) {
    printf("%s: sbrk test failed post-fork\n", s);
    exit(1);
  }
  if (pid == 0)
    exit(0);
  wait(&xstatus);
  exit(xstatus);
}

// 크게 늘린 힙의 마지막 페이지를 반환했다가 다시
// 받아 주소와 초기 내용을 검사한다.
void
sbrkmuch(char *s)
{
  enum { BIG = 100 * 1024 * 1024 };
  char *c, *oldbrk, *a, *lastaddr, *p;
  uint64 amt;

  oldbrk = sbrk(0);

  // 큰 영역을 확보한 뒤 마지막 바이트까지 쓸 수 있는지 확인한다.
  a = sbrk(0);
  amt = BIG - (uint64)a;
  p = sbrk(amt);
  if (p != a) {
    printf("%s: sbrk test failed to grow big address space; enough phys mem?\n",
           s);
    exit(1);
  }

  lastaddr = (char *)(BIG - 1);
  *lastaddr = 99;

  // 한 페이지를 반납한 뒤 힙 끝 주소가 그만큼 줄어야 한다.
  a = sbrk(0);
  c = sbrk(-PGSIZE);
  if (c == (char *)SBRK_ERROR) {
    printf("%s: sbrk could not deallocate\n", s);
    exit(1);
  }
  c = sbrk(0);
  if (c != a - PGSIZE) {
    printf("%s: sbrk deallocation produced wrong address, a %p c %p\n", s, a,
           c);
    exit(1);
  }

  // 방금 반납한 범위를 다시 요청한다.
  a = sbrk(0);
  c = sbrk(PGSIZE);
  if (c != a || sbrk(0) != a + PGSIZE) {
    printf("%s: sbrk re-allocation failed, a %p c %p\n", s, a, c);
    exit(1);
  }
  if (*lastaddr == 99) {
    // 새 페이지에 이전 내용이 남지 않아야 한다.
    printf("%s: sbrk de-allocation didn't really deallocate\n", s);
    exit(1);
  }

  a = sbrk(0);
  c = sbrk(-(sbrk(0) - oldbrk));
  if (c != a) {
    printf("%s: sbrk downsize failed, a %p c %p\n", s, a, c);
    exit(1);
  }
}

// 사용자 모드에서 커널 메모리 읽기를 시도한 자식은 커널에 의해 종료돼야 한다.
void
kernmem(char *s)
{
  char *a;
  int pid;

  for (a = (char *)(KERNBASE); a < (char *)(KERNBASE + 2000000); a += 50000) {
    pid = fork();
    if (pid < 0) {
      printf("%s: fork failed\n", s);
      exit(1);
    }
    if (pid == 0) {
      printf("%s: oops could read %p = %x\n", s, a, *a);
      exit(1);
    }
    int xstatus;
    wait(&xstatus);
    if (xstatus != -1) // 강제 종료된 자식의 상태는 -1이다.
      exit(1);
  }
}

// MAXVA부터 더 높은 비트의 주소까지 사용자 모드의 쓰기가 차단되는지 확인한다.
void
MAXVAplus(char *s)
{
  volatile uint64 a = MAXVA;
  for (; a != 0; a <<= 1) {
    int pid;
    pid = fork();
    if (pid < 0) {
      printf("%s: fork failed\n", s);
      exit(1);
    }
    if (pid == 0) {
      *(char *)a = 99;
      printf("%s: oops wrote %p\n", s, (void *)a);
      exit(1);
    }
    int xstatus;
    wait(&xstatus);
    if (xstatus != -1) // 잘못된 쓰기가 성공하거나 정상 종료하면 실패다.
      exit(1);
  }
}

// 물리 메모리를 소진시킨다. 할당 도중 실패했다면
// 앞서 확보한 페이지까지 회수해야 한다.
void
sbrkfail(char *s)
{
  enum { BIG = 100 * 1024 * 1024 };
  int i, xstatus;
  int fds[2];
  char scratch;
  char *c, *a;
  int pids[10];
  int pid;
  int failed;

  failed = 0;
  if (pipe(fds) != 0) {
    printf("%s: pipe() failed\n", s);
    exit(1);
  }
  for (i = 0; i < sizeof(pids) / sizeof(pids[0]); i++) {
    if ((pids[i] = fork()) == 0) {
      // 자식마다 큰 영역을 확보해 남은 메모리를 줄인다.
      if (sbrk(BIG - (uint64)sbrk(0)) == (char *)SBRK_ERROR)
        write(fds[1], "0", 1);
      else
        write(fds[1], "1", 1);
      // 부모가 종료를 요청할 때까지 할당한 메모리를 유지한다.
      for (;;)
        pause(1000);
    }
    if (pids[i] != -1) {
      read(fds[0], &scratch, 1);
      if (scratch == '0')
        failed = 1;
    }
  }
  if (!failed) {
    printf("%s: no allocation failed; allocate more?\n", s);
  }

  // 앞선 실패 경로에서 부분적으로 확보한 페이지를 반환했다면
  // 이 요청은 성공할 수 있다.
  c = sbrk(PGSIZE);
  for (i = 0; i < sizeof(pids) / sizeof(pids[0]); i++) {
    if (pids[i] == -1)
      continue;
    kill(pids[i]);
    wait(0);
  }
  if (c == (char *)SBRK_ERROR) {
    printf("%s: failed sbrk leaked memory\n", s);
    exit(1);
  }

  // 위에서 얻은 페이지가 있는 상태로 fork를 시도한다.
  pid = fork();
  if (pid < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }
  if (pid == 0) {
    // 남은 메모리보다 큰 요청으로 실패 경로를 다시 실행한다.
    a = sbrk(10 * BIG);
    if (a == (char *)SBRK_ERROR) {
      exit(0);
    }
    printf("%s: allocate a lot of memory succeeded %d\n", s, 10 * BIG);
    exit(1);
  }
  wait(&xstatus);
  if (xstatus != 0)
    exit(1);
}

// 새로 할당한 메모리를 시스템 호출의 입력과 출력 버퍼로 사용할 수 있어야 한다.
void
sbrkarg(char *s)
{
  char *a;
  int fd, n;

  a = sbrk(PGSIZE);
  fd = open("sbrk", O_CREATE | O_WRONLY);
  unlink("sbrk");
  if (fd < 0) {
    printf("%s: open sbrk failed\n", s);
    exit(1);
  }
  if ((n = write(fd, a, PGSIZE)) < 0) {
    printf("%s: write sbrk failed\n", s);
    exit(1);
  }
  close(fd);

  // 커널이 결과를 새 영역에 쓸 수 있는지 확인한다.
  a = sbrk(PGSIZE);
  if (pipe((int *)a) != 0) {
    printf("%s: pipe() failed\n", s);
    exit(1);
  }
}

// 여러 페이지의 시작 주소를 문자열 인자로 넘겨도 없는
// 파일에 대한 link는 실패해야 한다.
void
validatetest(char *s)
{
  int hi;
  uint64 p;

  hi = 1100 * 1024;
  for (p = 0; p <= (uint)hi; p += PGSIZE) {
    // 매핑되지 않았거나 문자열로 쓸 수 없는 주소를 포함한다.
    if (link("nosuchfile", (char *)p) != -1) {
      printf("%s: link should not succeed\n", s);
      exit(1);
    }
  }
}

// 초기값을 지정하지 않은 전역 변수(BSS)는 프로그램 시작 때 모두 0이어야 한다.
char uninit[10000];
void
bsstest(char *s)
{
  int i;

  for (i = 0; i < sizeof(uninit); i++) {
    if (uninit[i] != '\0') {
      printf("%s: bss test failed\n", s);
      exit(1);
    }
  }
}

// exec 인자가 사용자 스택에 다 들어가지 않으면 스택 아래의 코드나 데이터를
// 덮어쓰지 말고 오류를 반환해야 한다.
void
bigargtest(char *s)
{
  int pid, fd, xstatus;

  unlink("bigarg-ok");
  pid = fork();
  if (pid == 0) {
    static char *args[MAXARG];
    int i;
    char big[400];
    memset(big, ' ', sizeof(big));
    big[sizeof(big) - 1] = '\0';
    for (i = 0; i < MAXARG - 1; i++)
      args[i] = big;
    args[MAXARG - 1] = 0;
    // exec가 예상대로 실패해 돌아와야 다음 줄에서 부모가
    // 확인할 파일을 만들 수 있다.
    exec("echo", args);
    fd = open("bigarg-ok", O_CREATE);
    close(fd);
    exit(0);
  } else if (pid < 0) {
    printf("%s: bigargtest: fork failed\n", s);
    exit(1);
  }

  wait(&xstatus);
  if (xstatus != 0)
    exit(xstatus);
  fd = open("bigarg-ok", 0);
  if (fd < 0) {
    printf("%s: bigarg test failed!\n", s);
    exit(1);
  }
  close(fd);
}

// 블록이 고갈될 때까지 파일을 만드는 예전 검사다.
// 현재 실행 목록에는 포함되지 않는다.
// 아래 diskfull()이 공간 부족 시의 실패 처리를 검사한다.
void
fsfull()
{
  int nfiles;
  int fsblocks = 0;

  printf("fsfull test\n");

  for (nfiles = 0;; nfiles++) {
    char name[64];
    name[0] = 'f';
    name[1] = '0' + nfiles / 1000;
    name[2] = '0' + (nfiles % 1000) / 100;
    name[3] = '0' + (nfiles % 100) / 10;
    name[4] = '0' + (nfiles % 10);
    name[5] = '\0';
    printf("writing %s\n", name);
    int fd = open(name, O_CREATE | O_RDWR);
    if (fd < 0) {
      printf("open %s failed\n", name);
      break;
    }
    int total = 0;
    while (1) {
      int cc = write(fd, buf, BSIZE);
      if (cc < BSIZE)
        break;
      total += cc;
      fsblocks++;
    }
    printf("wrote %d bytes\n", total);
    close(fd);
    if (total == 0)
      break;
  }

  while (nfiles >= 0) {
    char name[64];
    name[0] = 'f';
    name[1] = '0' + nfiles / 1000;
    name[2] = '0' + (nfiles % 1000) / 100;
    name[3] = '0' + (nfiles % 100) / 10;
    name[4] = '0' + (nfiles % 10);
    name[5] = '\0';
    unlink(name);
    nfiles--;
  }

  printf("fsfull test finished, %d blocks\n", fsblocks);
}

// 사용자 영역의 마지막 바이트를 버퍼로 지정하고
// 음수 길이로 읽기를 요청해 오류 경로를 확인한다.
void
argptest(char *s)
{
  int fd;
  fd = open("init", O_RDONLY);
  if (fd < 0) {
    printf("%s: open failed\n", s);
    exit(1);
  }
  read(fd, sbrk(0) - 1, -1);
  close(fd);
}

// 사용자 스택 바로 아래 보호 페이지에 접근하면 페이지 폴트가 발생해야 한다.
void
stacktest(char *s)
{
  int pid;
  int xstatus;

  pid = fork();
  if (pid == 0) {
    char *sp = (char *)r_sp();
    sp -= USERSTACK * PGSIZE;
    // 이 주소를 역참조하는 순간 트랩이 발생해야 한다.
    printf("%s: stacktest: read below stack %d\n", s, *sp);
    exit(1);
  } else if (pid < 0) {
    printf("%s: fork failed\n", s);
    exit(1);
  }
  wait(&xstatus);
  if (xstatus == -1) // 커널이 접근을 차단하고 자식을 종료했다.
    exit(0);
  else
    exit(xstatus);
}

// 사용자 코드 페이지와 트램펄린 등 쓰기가 금지된 주소에
// 접근한 자식이 종료되는지 확인한다.
void
nowrite(char *s)
{
  int pid;
  int xstatus;
  uint64 addrs[] = {0,
                    0x80000000LL,
                    0x3fffffe000,
                    0x3ffffff000,
                    0x4000000000,
                    0xffffffffffffffff};

  for (int ai = 0; ai < sizeof(addrs) / sizeof(addrs[0]); ai++) {
    pid = fork();
    if (pid == 0) {
      volatile int *addr = (int *)addrs[ai];
      *addr = 10;
      printf("%s: write to %p did not fail!\n", s, addr);
      exit(0);
    } else if (pid < 0) {
      printf("%s: fork failed\n", s);
      exit(1);
    }
    wait(&xstatus);
    if (xstatus == 0) {
      // 쓰기를 시도한 자식이 강제로 종료되지 않았다.
      exit(1);
    }
  }
  exit(0);
}

// 과거 복사 함수들이 64비트 가상 주소를 uint로 줄여
// 상위 비트를 잃던 문제를 검사한다.
// 잘못된 주소를 받아도 커널에서 페이지 폴트가 발생하면 안 된다.
void *big = (void *)0xeaeb0b5b00002f5e;
void
pgbug(char *s)
{
  char *argv[1];
  argv[0] = 0;
  exec(big, argv);
  pipe(big);

  exit(0);
}

// 힙 끝을 0, 첫 페이지 내부, 같은 페이지 안의 더 낮은 주소로 옮긴다.
// 어떤 경우에도 크기 계산이나 페이지 회수 오류로 커널이 중단되면 안 된다.
void
sbrkbugs(char *s)
{
  int pid = fork();
  if (pid < 0) {
    printf("fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    int sz = (uint64)sbrk(0);
    // 사용자 메모리를 전부 반환한다.
    // p->sz도 0으로 바뀌어야 종료 시 다시 해제하지 않는다.
    sbrk(-sz);
    // 다음 사용자 명령을 가져올 페이지가 없어 폴트가 발생한다.
    exit(0);
  }
  wait(0);

  pid = fork();
  if (pid < 0) {
    printf("fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    int sz = (uint64)sbrk(0);
    // 첫 페이지 중간까지 남겼다면 그 페이지 자체는 해제하면 안 된다.
    sbrk(-(sz - 3500));
    exit(0);
  }
  wait(0);

  pid = fork();
  if (pid < 0) {
    printf("fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    // 힙 끝을 페이지 중간에 맞춘다.
    sbrk((10 * PGSIZE + 2048) - (uint64)sbrk(0));

    // 같은 페이지 안에서 조금 줄이면 크기만 바뀌고 해제할 페이지는 없다.
    sbrk(-10);

    exit(0);
  }
  wait(0);

  exit(0);
}

// 페이지 경계 조금 위까지 늘렸다가 경계 아래로 줄인다.
// 마지막으로 남은 페이지에서 경로를 읽고 파일 데이터를 주고받을 수 있어야 한다.
void
sbrklast(char *s)
{
  uint64 top = (uint64)sbrk(0);
  if ((top % PGSIZE) != 0)
    sbrk(PGSIZE - (top % PGSIZE));
  sbrk(PGSIZE);
  sbrk(10);
  sbrk(-20);
  top = (uint64)sbrk(0);
  char *p = (char *)(top - 64);
  p[0] = 'x';
  p[1] = '\0';
  int fd = open(p, O_RDWR | O_CREATE);
  write(fd, p, 1);
  close(fd);
  fd = open(p, O_RDWR);
  p[0] = '\0';
  read(fd, p, 1);
  if (p[0] != 'x')
    exit(1);
}

// 32비트 부호 있는 정수로 해석하면 큰 음수인 인자를 넘겨
// 크기 계산이 잘못되지 않는지 확인한다.
void
sbrk8000(char *s)
{
  sbrk(0x80000004);
  volatile char *top = sbrk(0);
  *(top - 1) = *(top - 1) + 1;
}

// 잘못된 인자로 exec를 반복해 실패할 때마다 임시 메모리가 회수되는지 검사한다.
void
badarg(char *s)
{
  for (int i = 0; i < 50000; i++) {
    char *argv[2];
    argv[0] = (char *)0xffffffff;
    argv[1] = 0;
    exec("echo", argv);
  }

  exit(0);
}

#define REGION_SZ (1024 * 1024 * 1024)

// 1 GiB를 예약하고 64페이지마다 한 곳씩 쓴다.
// 지연 할당은 접근한 페이지만 확보하므로
// 물리 메모리보다 넓은 주소 범위에서도 기록한 값을 다시 읽을 수 있다.
void
lazy_alloc(char *s)
{
  char *i, *prev_end, *new_end;

  prev_end = sbrklazy(REGION_SZ);
  if (prev_end == (char *)SBRK_ERROR) {
    printf("sbrklazy() failed\n");
    exit(1);
  }
  new_end = prev_end + REGION_SZ;

  for (i = prev_end + PGSIZE; i < new_end; i += 64 * PGSIZE)
    *(char **)i = i;

  for (i = prev_end + PGSIZE; i < new_end; i += 64 * PGSIZE) {
    if (*(char **)i != i) {
      printf("failed to read value from memory\n");
      exit(1);
    }
  }

  exit(0);
}

// 드문드문 접근한 영역을 자식에서 전부 해제한다.
// 이미 물리 페이지가 붙었던 주소라도
// 해제 후 다시 접근하면 자식이 정상 종료하기 전에 폴트가 발생해야 한다.
void
lazy_unmap(char *s)
{
  int pid;
  char *i, *prev_end, *new_end;

  prev_end = sbrklazy(REGION_SZ);
  if (prev_end == (char *)SBRK_ERROR) {
    printf("sbrklazy() failed\n");
    exit(1);
  }
  new_end = prev_end + REGION_SZ;

  for (i = prev_end + PGSIZE; i < new_end; i += PGSIZE * PGSIZE)
    *(char **)i = i;

  for (i = prev_end + PGSIZE; i < new_end; i += PGSIZE * PGSIZE) {
    pid = fork();
    if (pid < 0) {
      printf("error forking\n");
      exit(1);
    } else if (pid == 0) {
      sbrklazy(-1L * REGION_SZ);
      *(char **)i = i;
      exit(0);
    } else {
      int status;
      wait(&status);
      if (status == 0) {
        printf("memory not unmapped\n");
        exit(1);
      }
    }
  }

  exit(0);
}

// 지연 할당으로 예약한 주소와 애초에 허용되지 않은
// 주소를 커널이 구분하는지 확인한다.
void
lazy_copy(char *s)
{
  // 처음 접근하는 페이지의 경로 문자열을 copyinstr로 읽게 한다.
  {
    char *p = sbrk(0);
    sbrklazy(4 * PGSIZE);
    open(p + 8192, 0);
  }

  {
    void *xx = sbrk(0);
    void *ret = sbrk(-(((uint64)xx) + 1));
    if (ret != xx) {
      printf("sbrk(sbrk(0)+1) returned %p, not old sz\n", ret);
      exit(1);
    }
  }

  // 아래 주소는 사용자 버퍼로 쓸 수 없으므로 read와 write 모두 실패해야 한다.
  unsigned long bad[] = {
    0x3fffffc000, 0x3fffffd000, 0x3fffffe000,
    0x3ffffff000, 0x4000000000, 0x8000000000,
  };
  for (int i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    int fd = open("README", 0);
    if (fd < 0) {
      printf("cannot open README\n");
      exit(1);
    }
    if (read(fd, (char *)bad[i], 512) >= 0) {
      printf("read succeeded\n");
      exit(1);
    }
    close(fd);
    fd = open("junk", O_CREATE | O_RDWR | O_TRUNC);
    if (fd < 0) {
      printf("cannot open junk\n");
      exit(1);
    }
    if (write(fd, (char *)bad[i], 512) >= 0) {
      printf("write succeeded\n");
      exit(1);
    }
    close(fd);
  }

  exit(0);
}

// 첫 페이지의 마지막 바이트에 /를 두고 다음 페이지는 건드리지 않는다.
// copyinstr가 두 번째 페이지를 지연 할당해 첫 바이트의
// 0을 읽으면 경로는 루트가 된다.
void
lazy_copyinstr(char *s)
{
  char *p = sbrk(0);
  sbrk(PGSIZE - ((uint64)p % PGSIZE));

  p = sbrk(0);
  if ((uint64)p % PGSIZE != 0) {
    printf("%s: sbrk did not align\n", s);
    exit(1);
  }

  sbrklazy(2 * PGSIZE);
  p[4095] = '/';
  int fd = open(&p[4095], O_RDONLY);
  if (fd < 0) {
    printf("could not open /");
    exit(1);
  }

  struct stat st;
  int r = fstat(fd, &st);
  if (r < 0) {
    printf("could not stat /");
    exit(1);
  }

  if (st.type != T_DIR) {
    printf("/ is not T_DIR");
    exit(1);
  }

  close(fd);
}

// 트랩 프레임 직전까지 힙을 늘린다. 마지막 한 페이지는 쓸 수 있지만
// 그 위는 두 할당 방식 모두 거부해야 한다.
void
lazy_sbrk(char *s)
{
  // sbrk의 크기 인자가 int이므로 1 GiB씩 나누어 MAXVA 근처까지 접근한다.
  char *p = sbrk(0);
  while ((uint64)p < MAXVA - (1 << 30)) {
    p = sbrklazy(1 << 30);
    if (p == SBRK_ERROR) {
      printf("sbrklazy(%d) returned %p\n", 1 << 30, p);
      exit(1);
    }

    p = sbrklazy(0);
  }

  int n = TRAPFRAME - PGSIZE - (uint64)p;

  char *p1 = sbrklazy(n);
  if (p1 == SBRK_ERROR || p1 != p) {
    printf("sbrklazy(%d) returned %p, not expected %p\n", n, p1, p);
    exit(1);
  }

  p = sbrk(PGSIZE);
  if (p == SBRK_ERROR || (uint64)p != TRAPFRAME - PGSIZE) {
    printf("sbrk(%d) returned %p, not expected TRAPFRAME-PGSIZE\n", PGSIZE, p);
    exit(1);
  }

  p[0] = 1;
  if (p[1] != 0) {
    printf("sbrk() returned non-zero-filled memory\n");
    exit(1);
  }

  // 한 바이트만 더 요청해도 예약된 트랩 프레임 영역에 들어간다.
  p = sbrk(1);
  if ((uint64)p != -1) {
    printf("sbrk(1) returned %p, expected error\n", p);
    exit(1);
  }

  p = sbrklazy(1);
  if ((uint64)p != -1) {
    printf("sbrklazy(1) returned %p, expected error\n", p);
    exit(1);
  }

  exit(0);
}

// 쓰기가 중간에 실패하더라도 이미 바뀐 바이트가 디스크와
// 캐시에서 일치하는지 검사한다.
void
partial_write(char *s)
{
  // 파일에 A를 기록한 뒤 페이지 경계를 걸치는 두 바이트로 덮어쓴다.
  // 첫 바이트 X는 읽을 수 있지만 다음 페이지는 매핑되지 않아 write는 실패한다.
  // 다른 파일을 크게 써서 캐시 교체를 유도한 뒤에도 X가 남아 있어야 한다.
  // A로 돌아간다면 첫 바이트가 바뀐 블록을 로그에 등록하지 않은 것이다.

  unlink("testfile");
  int fd = open("testfile", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("%s: cannot create testfile\n", s);
    exit(1);
  }

  int cc = write(fd, "A", 1);
  if (cc != 1) {
    printf("%s: could not write A\n", s);
    exit(1);
  }

  close(fd);
  fd = open("testfile", O_RDWR);
  if (fd < 0) {
    printf("%s: cannot re-open testfile\n", s);
    exit(1);
  }

  char *p = sbrk(0);
  sbrk(PGSIZE - ((uint64)p % PGSIZE));

  p = sbrk(0);
  if ((uint64)p % PGSIZE != 0) {
    printf("%s: sbrk did not align\n", s);
    exit(1);
  }

  p[-1] = 'X';

  cc = write(fd, p - 1, 2);
  if (cc != -1) {
    printf("%s: write succeeded, should have failed\n", s);
    exit(1);
  }

  close(fd);

  fd = open("testfile", O_RDONLY);
  if (fd < 0) {
    printf("%s: cannot re-open testfile\n", s);
    exit(1);
  }

  char b;
  cc = read(fd, &b, 1);
  if (cc != 1) {
    printf("%s: cannot read testfile\n", s);
    exit(1);
  }

  close(fd);

  if (b != 'X') {
    printf("%s: read returned %c, expected X\n", s, b);
    exit(1);
  }

  fd = open("bigfile", O_CREATE | O_RDWR);
  for (int i = 0; i < 64; i++) {
    char buf[1024];
    memset(buf, 0, sizeof(buf));
    cc = write(fd, buf, sizeof(buf));
    if (cc != sizeof(buf)) {
      printf("%s: could not write to bigfile\n", s);
      exit(-1);
    }
  }
  close(fd);

  unlink("bigfile");

  fd = open("testfile", O_RDONLY);
  if (fd < 0) {
    printf("%s: cannot re-open testfile\n", s);
    exit(1);
  }

  cc = read(fd, &b, 1);
  if (cc != 1) {
    printf("%s: cannot read testfile\n", s);
    exit(1);
  }

  close(fd);

  if (b != 'X') {
    printf("%s: read returned %c, expected X\n", s, b);
    exit(1);
  }

  unlink("testfile");
}

// 현재 디렉터리와 그 부모를 차례로 삭제한다.
// 남아 있는 작업 디렉터리 참조를 통해
// 이미 지워진 부모로 이동하거나 그 안에 파일을 만들 수 없어야 한다.
void
unlinkcwd(char *s)
{
  if (mkdir("/a") < 0) {
    printf("%s: mkdir /a failed\n", s);
    exit(1);
  }
  if (mkdir("/a/b") < 0) {
    printf("%s: mkdir /a/b failed\n", s);
    exit(1);
  }
  if (chdir("/a/b") < 0) {
    printf("%s: chdir failed\n", s);
    exit(1);
  }
  if (unlink("/a/b") < 0) {
    printf("%s: unlink /a/b failed\n", s);
    exit(1);
  }
  if (unlink("/a") < 0) {
    printf("%s: unlink /a failed\n", s);
    exit(1);
  }
  if (open("../", O_RDONLY) > 0) {
    printf("%s: open ../ non-existing directory\n", s);
  }
  if (open("../c", O_CREATE) > 0) {
    printf("%s: create ../c non-existing file\n", s);
  }
}

// 함수와 명령줄에서 사용할 검사 이름을 짝지어 실행 목록을 만든다.
struct test {
  void (*f)(char *);
  char *s;
} quicktests[] = {
  {copyin, "copyin"},
  {copyout, "copyout"},
  {copyinstr1, "copyinstr1"},
  {copyinstr2, "copyinstr2"},
  {copyinstr3, "copyinstr3"},
  {rwsbrk, "rwsbrk"},
  {truncate1, "truncate1"},
  {truncate2, "truncate2"},
  {truncate3, "truncate3"},
  {openiputtest, "openiput"},
  {exitiputtest, "exitiput"},
  {iputtest, "iput"},
  {opentest, "opentest"},
  {writetest, "writetest"},
  {writebig, "writebig"},
  {createtest, "createtest"},
  {dirtest, "dirtest"},
  {exectest, "exectest"},
  {pipezero, "pipezero"},
  {pipe1, "pipe1"},
  {killstatus, "killstatus"},
  {killzero, "killzero"},
  {preempt, "preempt"},
  {exitwait, "exitwait"},
  {reparent, "reparent"},
  {twochildren, "twochildren"},
  {forkfork, "forkfork"},
  {forkforkfork, "forkforkfork"},
  {reparent2, "reparent2"},
  {mem, "mem"},
  {sharedfd, "sharedfd"},
  {fourfiles, "fourfiles"},
  {createdelete, "createdelete"},
  {unlinkread, "unlinkread"},
  {linktest, "linktest"},
  {concreate, "concreate"},
  {linkunlink, "linkunlink"},
  {subdir, "subdir"},
  {bigwrite, "bigwrite"},
  {bigfile, "bigfile"},
  {fourteen, "fourteen"},
  {rmdot, "rmdot"},
  {dirfile, "dirfile"},
  {iref, "iref"},
  {forktest, "forktest"},
  {sbrkbasic, "sbrkbasic"},
  {sbrkmuch, "sbrkmuch"},
  {kernmem, "kernmem"},
  {MAXVAplus, "MAXVAplus"},
  {sbrkfail, "sbrkfail"},
  {sbrkarg, "sbrkarg"},
  {validatetest, "validatetest"},
  {bsstest, "bsstest"},
  {bigargtest, "bigargtest"},
  {argptest, "argptest"},
  {stacktest, "stacktest"},
  {nowrite, "nowrite"},
  {pgbug, "pgbug"},
  {sbrkbugs, "sbrkbugs"},
  {sbrklast, "sbrklast"},
  {sbrk8000, "sbrk8000"},
  {badarg, "badarg"},
  {lazy_alloc, "lazy_alloc"},
  {lazy_unmap, "lazy_unmap"},
  {lazy_copy, "lazy_copy"},
  {lazy_copyinstr, "lazy_copyinstr"},
  {lazy_sbrk, "lazy_sbrk"},
  {partial_write, "partial_write"},
  {unlinkcwd, "unlinkcwd"},
  {0, 0},
};

// 시간이 오래 걸리는 검사 모음이다. -q로 실행하면 이 목록은 생략한다.

// 디렉터리 자체가 간접 블록을 쓸 만큼 많은 항목을 만든 뒤 다시 삭제한다.
void
bigdir(char *s)
{
  enum { N = 500 };
  int i, fd;
  char name[10];

  unlink("bd");

  fd = open("bd", O_CREATE);
  if (fd < 0) {
    printf("%s: bigdir create failed\n", s);
    exit(1);
  }
  close(fd);

  for (i = 0; i < N; i++) {
    name[0] = 'x';
    name[1] = '0' + (i / 64);
    name[2] = '0' + (i % 64);
    name[3] = '\0';
    if (link("bd", name) != 0) {
      printf("%s: bigdir i=%d link(bd, %s) failed\n", s, i, name);
      exit(1);
    }
  }

  unlink("bd");
  for (i = 0; i < N; i++) {
    name[0] = 'x';
    name[1] = '0' + (i / 64);
    name[2] = '0' + (i % 64);
    name[3] = '\0';
    if (unlink(name) != 0) {
      printf("%s: bigdir unlink failed", s);
      exit(1);
    }
  }
}

// 여러 프로세스가 동시에 디스크에 써서 VirtIO 서술자 할당과
// 완료 처리 중 교착 상태를 검사한다.
void
manywrites(char *s)
{
  int nchildren = 4;
  int howmany = 30; // 값을 키우면 동시 쓰기 부하가 늘어난다.

  for (int ci = 0; ci < nchildren; ci++) {
    int pid = fork();
    if (pid < 0) {
      printf("fork failed\n");
      exit(1);
    }

    if (pid == 0) {
      char name[3];
      name[0] = 'b';
      name[1] = 'a' + ci;
      name[2] = '\0';
      unlink(name);

      for (int iters = 0; iters < howmany; iters++) {
        for (int i = 0; i < ci + 1; i++) {
          int fd = open(name, O_CREATE | O_RDWR);
          if (fd < 0) {
            printf("%s: cannot create %s\n", s, name);
            exit(1);
          }
          int sz = sizeof(buf);
          int cc = write(fd, buf, sz);
          if (cc != sz) {
            printf("%s: write(%d) ret %d\n", s, sz, cc);
            exit(1);
          }
          close(fd);
        }
        unlink(name);
      }

      unlink(name);
      exit(0);
    }
  }

  for (int ci = 0; ci < nchildren; ci++) {
    int st = 0;
    wait(&st);
    if (st != 0)
      exit(st);
  }
  exit(0);
}

// 잘못된 버퍼로 파일 쓰기에 실패한 뒤 파일을 지운다.
// 쓰기 도중 얻은 블록도 반환돼야 한다.
// 누수가 있다면 남은 블록 수보다 많이 반복했을 때 디스크가 고갈된다.
// 파일 시스템 크기를 바꾸면 assumed_free의 반복 횟수도 확인해야 한다.
void
badwrite(char *s)
{
  int assumed_free = 600;

  unlink("junk");
  for (int i = 0; i < assumed_free; i++) {
    int fd = open("junk", O_CREATE | O_WRONLY);
    if (fd < 0) {
      printf("open junk failed\n");
      exit(1);
    }
    write(fd, (char *)0xffffffffffL, 1);
    close(fd);
    unlink("junk");
  }

  int fd = open("junk", O_CREATE | O_WRONLY);
  if (fd < 0) {
    printf("open junk failed\n");
    exit(1);
  }
  if (write(fd, "x", 1) != 1) {
    printf("write failed\n");
    exit(1);
  }
  close(fd);
  unlink("junk");

  exit(0);
}

// 메모리가 거의 없는 상태에서 exec가 중간에 실패해도 커널이
// 임시 자원을 정리할 수 있어야 한다.
void
execout(char *s)
{
  for (int avail = 0; avail < 15; avail++) {
    int pid = fork();
    if (pid < 0) {
      printf("fork failed\n");
      exit(1);
    } else if (pid == 0) {
      // 더 할당할 수 없을 때까지 메모리를 확보한다.
      while (1) {
        char *a = sbrk(PGSIZE);
        if (a == SBRK_ERROR)
          break;
        *(a + PGSIZE - 1) = 1;
      }

      // exec가 일부 단계를 진행한 뒤 실패하게 하려고 몇 페이지만 돌려준다.
      for (int i = 0; i < avail; i++)
        sbrk(-PGSIZE);

      close(1);
      char *args[] = {"echo", "x", 0};
      exec("echo", args);
      exit(0);
    } else {
      wait((int *)0);
    }
  }

  exit(0);
}

// 디스크 공간이 없어도 커널이 중단되지 않고 파일 연산이 실패하는지 확인한다.
void
diskfull(char *s)
{
  int fi;
  int done = 0;

  unlink("diskfulldir");

  for (fi = 0; done == 0 && '0' + fi < 0177; fi++) {
    char name[32];
    name[0] = 'b';
    name[1] = 'i';
    name[2] = 'g';
    name[3] = '0' + fi;
    name[4] = '\0';
    unlink(name);
    int fd = open(name, O_CREATE | O_RDWR | O_TRUNC);
    if (fd < 0) {
      // 블록보다 아이노드가 먼저 고갈된 경우다.
      printf("%s: could not create file %s\n", s, name);
      done = 1;
      break;
    }
    for (int i = 0; i < MAXFILE; i++) {
      char buf[BSIZE];
      if (write(fd, buf, BSIZE) != BSIZE) {
        done = 1;
        close(fd);
        break;
      }
    }
    close(fd);
  }

  // 빈 블록이 없을 때 디렉터리 확장이 필요해지면
  // dirlink가 오류를 반환해야 한다.
  // 기존 디렉터리에 빈 칸이 있을 수 있으므로 생성을 여러 번 시도한다.
  int nzz = 128;
  for (int i = 0; i < nzz; i++) {
    char name[32];
    name[0] = 'z';
    name[1] = 'z';
    name[2] = '0' + (i / 32);
    name[3] = '0' + (i % 32);
    name[4] = '\0';
    unlink(name);
    int fd = open(name, O_CREATE | O_RDWR | O_TRUNC);
    if (fd < 0)
      break;
    close(fd);
  }

  // 새 디렉터리에는 데이터 블록이 필요하므로 이 mkdir는 실패해야 한다.
  if (mkdir("diskfulldir") == 0)
    printf("%s: mkdir(diskfulldir) unexpectedly succeeded!\n", s);

  unlink("diskfulldir");

  for (int i = 0; i < nzz; i++) {
    char name[32];
    name[0] = 'z';
    name[1] = 'z';
    name[2] = '0' + (i / 32);
    name[3] = '0' + (i % 32);
    name[4] = '\0';
    unlink(name);
  }

  for (int i = 0; '0' + i < 0177; i++) {
    char name[32];
    name[0] = 'b';
    name[1] = 'i';
    name[2] = 'g';
    name[3] = '0' + i;
    name[4] = '\0';
    unlink(name);
  }
}

// 아이노드가 고갈될 때까지 파일을 만들고 정리한다.
// 자원 부족은 정상적인 실패로 처리해야 한다.
void
outofinodes(char *s)
{
  int nzz = 32 * 32;
  for (int i = 0; i < nzz; i++) {
    char name[32];
    name[0] = 'z';
    name[1] = 'z';
    name[2] = '0' + (i / 32);
    name[3] = '0' + (i % 32);
    name[4] = '\0';
    unlink(name);
    int fd = open(name, O_CREATE | O_RDWR | O_TRUNC);
    if (fd < 0) {
      // 어느 시점에 새 파일 생성이 실패하는 것이 예상한 결과다.
      break;
    }
    close(fd);
  }

  for (int i = 0; i < nzz; i++) {
    char name[32];
    name[0] = 'z';
    name[1] = 'z';
    name[2] = '0' + (i / 32);
    name[3] = '0' + (i % 32);
    name[4] = '\0';
    unlink(name);
  }
}

// 하드 링크를 여러 디렉터리에 나누어 만들며 nlink가 short의
// 양수 범위를 넘기 전에 멈추는지 확인한다.
// 기본 실행 목록에서는 이 검사가 주석 처리되어 있다.
void
linkoverflow(char *s)
{
  enum { TARGET = 32768 };
  enum { DIRS = 64 };
  struct stat st;
  int i;

  unlink("/lof");
  int fd = open("/lof", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("%s: cannot create /lof\n", s);
    exit(1);
  }
  close(fd);

  for (i = 0; i < TARGET; i++) {
    int d = i % DIRS;
    int f = i / DIRS;

    char pn[16];
    pn[0] = '/';
    pn[1] = 'd';
    pn[2] = '_';
    pn[3] = 'a' + (d / 16);
    pn[4] = 'a' + (d % 16);
    pn[5] = '\0';
    if (f == 0 && mkdir(pn) < 0) {
      printf("%s: mkdir(%s) failed\n", s, pn);
      exit(1);
    }

    pn[5] = '/';
    pn[6] = 'l';
    pn[7] = 'a' + (f / 256);
    pn[8] = 'a' + ((f / 16) % 16);
    pn[9] = 'a' + (f % 16);
    pn[10] = '\0';

    if (link("/lof", pn) < 0) {
      if (stat("/lof", &st) < 0) {
        printf("%s: stat(/lof) failed\n", s);
        exit(1);
      }
      if (st.nlink >= 32767) {
        // 링크 수가 상한에 도달해 추가 요청이 올바르게 거부됐다.
        break;
      }
      printf("%s: link failed after %d links (nlink=%d)\n", s, i, st.nlink);
      exit(1);
    }

    if (i % 100 == 0) {
      printf("%s: i=%d, pn=%s\n", s, i, pn);
    }
  }

  if (stat("/lof", &st) < 0) {
    printf("%s: stat(/lof) failed\n", s);
    exit(1);
  }

  unlink("/lof");

  if (st.nlink < 0) {
    printf("%s: negative link count: %d\n", s, st.nlink);
    exit(1);
  }
}

struct test slowtests[] = {
  {bigdir, "bigdir"},
  {manywrites, "manywrites"},
  {badwrite, "badwrite"},
  {execout, "execout"},
  {diskfull, "diskfull"},
  {outofinodes, "outofinodes"},
  // {linkoverflow, "linkoverflow"},

  {0, 0},
};

// 검사 실행과 결과 집계

// 각 검사를 별도 자식에서 실행한다.
// 부모는 종료 상태가 0이면 성공으로 보고 1을 반환한다.
int
run(void f(char *), char *s)
{
  int pid;
  int xstatus;

  printf("test %s: ", s);
  if ((pid = fork()) < 0) {
    printf("runtest: fork error\n");
    exit(1);
  }
  if (pid == 0) {
    f(s);
    exit(0);
  } else {
    wait(&xstatus);
    if (xstatus != 0)
      printf("FAILED\n");
    else
      printf("OK\n");
    return xstatus == 0;
  }
}

// 지정한 이름과 일치하는 검사만 골라 실행 횟수를 센다.
// 이름이 없으면 목록 전체를 순회한다.
int
runtests(struct test *tests, char *justone, int continuous)
{
  int ntests = 0;
  for (struct test *t = tests; t->s != 0; t++) {
    if ((justone == 0) || strcmp(t->s, justone) == 0) {
      ntests++;
      if (!run(t->f, t->s)) {
        if (continuous != 2) {
          printf("SOME TESTS FAILED\n");
          return -1;
        }
      }
    }
  }
  return ntests;
}

// sbrk로 한 페이지씩 확보해 여유 페이지 수를 추정한 뒤
// 힙을 원래 크기로 되돌린다.
int
countfree()
{
  int n = 0;
  uint64 sz0 = (uint64)sbrk(0);
  while (1) {
    char *a = sbrk(PGSIZE);
    if (a == SBRK_ERROR) {
      break;
    }
    n += 1;
  }
  sbrk(-((uint64)sbrk(0) - sz0));
  return n;
}

// 빠른 검사와 느린 검사를 차례로 실행한다.
// 실행 전후의 가용 페이지 수를 비교해 누수를 찾는다.
int
drivetests(int quick, int continuous, char *justone)
{
  do {
    printf("usertests starting\n");
    int free0 = countfree();
    int free1 = 0;
    int ntests = 0;
    int n;
    n = runtests(quicktests, justone, continuous);
    if (n < 0) {
      if (continuous != 2) {
        return 1;
      }
    } else {
      ntests += n;
    }
    if (!quick) {
      if (justone == 0)
        printf("usertests slow tests starting\n");
      n = runtests(slowtests, justone, continuous);
      if (n < 0) {
        if (continuous != 2) {
          return 1;
        }
      } else {
        ntests += n;
      }
    }
    if ((free1 = countfree()) < free0) {
      printf("FAILED -- lost some free pages %d (out of %d)\n", free1, free0);
      if (continuous != 2) {
        return 1;
      }
    }
    if (justone != 0 && ntests == 0) {
      printf("NO TESTS EXECUTED\n");
      return 1;
    }
  } while (continuous);
  return 0;
}

// -q는 빠른 검사만 실행한다.
// -c는 실패할 때까지 반복하고 -C는 실패해도 계속한다.
int
main(int argc, char *argv[])
{
  int continuous = 0;
  int quick = 0;
  char *justone = 0;

  if (argc == 2 && strcmp(argv[1], "-q") == 0) {
    quick = 1;
  } else if (argc == 2 && strcmp(argv[1], "-c") == 0) {
    continuous = 1;
  } else if (argc == 2 && strcmp(argv[1], "-C") == 0) {
    continuous = 2;
  } else if (argc == 2 && argv[1][0] != '-') {
    justone = argv[1];
  } else if (argc > 1) {
    printf("Usage: usertests [-c] [-C] [-q] [testname]\n");
    exit(1);
  }
  if (drivetests(quick, continuous, justone)) {
    exit(1);
  }
  printf("ALL TESTS PASSED\n");
  exit(0);
}
