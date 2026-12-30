// 줄 단위로 정규식을 검색한다. ^는 시작, $는 끝,
// 점은 임의의 한 문자, *는 앞 문자의 반복이다.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

char buf[1024];
int match(char *, char *);

// 줄바꿈까지 들어온 줄만 비교한다.
// m은 다음 입력과 이어 붙일 바이트 수를 추적한다.
void
grep(char *pattern, int fd)
{
  int n, m;
  char *p, *q;

  m = 0;
  while ((n = read(fd, buf + m, sizeof(buf) - m - 1)) > 0) {
    m += n;
    buf[m] = '\0';
    p = buf;
    while ((q = strchr(p, '\n')) != 0) {
      // 줄바꿈을 잠시 널 문자로 바꿔 한 줄만 검사하고 출력할 때 원상 복구한다.
      *q = 0;
      if (match(pattern, p)) {
        *q = '\n';
        write(1, p, q + 1 - p);
      }
      p = q + 1;
    }
    if (m > 0) {
      // 마지막 미완성 줄을 버퍼 앞으로 옮겨 다음 read가 그 뒤를 채우게 한다.
      m -= p - buf;
      memmove(buf, p, m);
    }
  }
}

// 첫 인자는 패턴이다. 뒤에 파일 이름이 없으면 표준 입력에서 찾는다.
int
main(int argc, char *argv[])
{
  int fd, i;
  char *pattern;

  if (argc <= 1) {
    fprintf(2, "usage: grep pattern [file ...]\n");
    exit(1);
  }
  pattern = argv[1];

  if (argc <= 2) {
    grep(pattern, 0);
    exit(0);
  }

  for (i = 2; i < argc; i++) {
    if ((fd = open(argv[i], O_RDONLY)) < 0) {
      printf("grep: cannot open %s\n", argv[i]);
      exit(1);
    }
    grep(pattern, fd);
    close(fd);
  }
  exit(0);
}

// 아래 정규식 비교기는 Kernighan과 Pike의 The Practice
// of Programming 9장에 나온다.
// https://www.cs.princeton.edu/courses/archive/spr09/cos333/beautiful.html

int matchhere(char *, char *);
int matchstar(int, char *, char *);

// ^로 시작하면 첫 위치에서만 검사한다.
// 그렇지 않으면 시작 위치를 한 글자씩 옮겨 본다.
int
match(char *re, char *text)
{
  if (re[0] == '^')
    return matchhere(re + 1, text);
  do { // 문자열 끝의 빈 부분도 후보에 포함한다.
    if (matchhere(re, text))
      return 1;
  } while (*text++ != '\0');
  return 0;
}

// 현재 위치부터 패턴을 대조한다. 문자 하나가 맞으면
// 양쪽을 한 칸씩 전진해 재귀 호출한다.
int
matchhere(char *re, char *text)
{
  if (re[0] == '\0')
    return 1;
  if (re[1] == '*')
    return matchstar(re[0], re + 2, text);
  if (re[0] == '$' && re[1] == '\0')
    return *text == '\0';
  if (*text != '\0' && (re[0] == '.' || re[0] == *text))
    return matchhere(re + 1, text + 1);
  return 0;
}

// c가 반복되는 구간에서 나머지 패턴 re가 시작할 수 있는 위치를 찾는다.
int
matchstar(int c, char *re, char *text)
{
  do { // 반복 횟수가 0인 경우부터 검사한다.
    if (matchhere(re, text))
      return 1;
  } while (*text != '\0' && (*text++ == c || c == '.'));
  return 0;
}
