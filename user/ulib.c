#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "kernel/riscv.h"
#include "kernel/vm.h"
#include "user/user.h"

// 사용자 프로그램의 시작점이다. main이 직접 exit를 호출하지 않고 반환해도
// 그 반환값을 종료 상태로 부모에게 전달한다.
void
start(int argc, char **argv)
{
  int r;
  extern int main(int argc, char **argv);
  r = main(argc, argv);
  exit(r);
}

// 끝의 널 문자까지 복사하고 목적지의 시작 주소를 반환한다.
// 공간은 호출자가 확보한다.
char *
strcpy(char *s, const char *t)
{
  char *os;

  os = s;
  while ((*s++ = *t++) != 0)
    ;
  return os;
}

// 처음 다른 바이트의 차이로 문자열의 순서를 정한다.
// 둘 다 같은 위치에서 끝나면 0이다.
int
strcmp(const char *p, const char *q)
{
  while (*p && *p == *q)
    p++, q++;
  return (uchar)*p - (uchar)*q;
}

// 널 문자가 나오기 전까지의 바이트 수를 센다.
uint
strlen(const char *s)
{
  int n;

  for (n = 0; s[n]; n++)
    ;
  return n;
}

// dst부터 n바이트를 같은 값으로 채운다.
void *
memset(void *dst, int c, uint n)
{
  char *cdst = (char *)dst;
  int i;
  for (i = 0; i < n; i++) {
    cdst[i] = c;
  }
  return dst;
}

// 널 문자 앞에서 c가 처음 나타나는 위치를 반환한다. 찾지 못하면 0이다.
char *
strchr(const char *s, char c)
{
  for (; *s; s++)
    if (*s == c)
      return (char *)s;
  return 0;
}

// 표준 입력에서 한 글자씩 읽는다.
// 줄 끝 문자는 버퍼에 남기고 널 문자를 붙일 한 칸을 비워 둔다.
char *
gets(char *buf, int max)
{
  int i, cc;
  char c;

  for (i = 0; i + 1 < max;) {
    cc = read(0, &c, 1);
    if (cc < 1)
      break;
    buf[i++] = c;
    if (c == '\n' || c == '\r')
      break;
  }
  buf[i] = '\0';
  return buf;
}

// 경로를 잠시 열어 fstat로 속성을 얻고 성공 여부와 관계없이 연 파일을 닫는다.
int
stat(const char *n, struct stat *st)
{
  int fd;
  int r;

  fd = open(n, O_RDONLY);
  if (fd < 0)
    return -1;
  r = fstat(fd, st);
  close(fd);
  return r;
}

// 맨 앞의 연속된 십진 숫자만 정수로 바꾼다.
// 공백이나 부호는 따로 처리하지 않는다.
int
atoi(const char *s)
{
  int n;

  n = 0;
  while ('0' <= *s && *s <= '9')
    n = n * 10 + *s++ - '0';
  return n;
}

// 두 영역이 겹쳐도 복사 전 원본을 보존하도록
// 목적지 위치에 따라 복사 방향을 정한다.
void *
memmove(void *vdst, const void *vsrc, int n)
{
  char *dst;
  const char *src;

  dst = vdst;
  src = vsrc;
  if (src > dst) {
    while (n-- > 0)
      *dst++ = *src++;
  } else {
    dst += n;
    src += n;
    while (n-- > 0)
      *--dst = *--src;
  }
  return vdst;
}

// 문자열과 달리 중간에 0이 있어도 n바이트까지 비교한다.
// 첫 차이가 있으면 즉시 반환한다.
int
memcmp(const void *s1, const void *s2, uint n)
{
  const char *p1 = s1, *p2 = s2;
  while (n-- > 0) {
    if (*p1 != *p2) {
      return *p1 - *p2;
    }
    p1++;
    p2++;
  }
  return 0;
}

// 바이트 복사 구현을 memmove와 공유한다.
void *
memcpy(void *dst, const void *src, uint n)
{
  return memmove(dst, src, n);
}

// 힙을 늘리면서 물리 페이지를 즉시 확보한다.
// n이 0이면 현재 힙 끝 주소를 얻는다.
char *
sbrk(int n)
{
  return sys_sbrk(n, SBRK_EAGER);
}

// 힙을 늘릴 때 주소 범위만 예약한다.
// 페이지에 처음 접근할 때 커널이 물리 메모리를 붙인다.
char *
sbrklazy(int n)
{
  return sys_sbrk(n, SBRK_LAZY);
}
