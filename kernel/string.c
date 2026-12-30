// 커널은 표준 C 라이브러리를 링크하지 않으므로
// 메모리와 문자열 연산을 직접 제공한다.

#include "types.h"

// dst의 첫 n바이트를 c의 하위 한 바이트로 채우고 시작 주소를 반환한다.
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

// 두 영역을 부호 없는 바이트 단위로 비교해 처음 다른 값의 차이를 반환한다.
int
memcmp(const void *v1, const void *v2, uint n)
{
  const uchar *s1, *s2;

  s1 = v1;
  s2 = v2;
  while (n-- > 0) {
    if (*s1 != *s2)
      return *s1 - *s2;
    s1++, s2++;
  }

  return 0;
}

// 원본과 목적지가 겹쳐도 아직 읽지 않은 바이트가 덮어써지지 않도록
// 복사 방향을 고른다.
void *
memmove(void *dst, const void *src, uint n)
{
  const char *s;
  char *d;

  if (n == 0)
    return dst;

  s = src;
  d = dst;
  // 목적지가 원본 중간에서 시작하면 뒤에서 앞으로 복사한다.
  if (s < d && s + n > d) {
    s += n;
    d += n;
    while (n-- > 0)
      *--d = *--s;
  } else
    while (n-- > 0)
      *d++ = *s++;

  return dst;
}

// GCC가 생성할 수 있는 memcpy 호출도 처리한다.
// 커널에서는 memmove를 직접 사용한다.
void *
memcpy(void *dst, const void *src, uint n)
{
  return memmove(dst, src, n);
}

// 널 문자나 첫 차이를 만날 때까지 최대 n바이트만 비교한다.
int
strncmp(const char *p, const char *q, uint n)
{
  while (n > 0 && *p && *p == *q)
    n--, p++, q++;
  if (n == 0)
    return 0;
  return (uchar)*p - (uchar)*q;
}

// 고정 길이 필드에 복사하고 남은 칸을 0으로 채운다.
// 길이가 n 이상이면 끝에 널 문자가 없다.
char *
strncpy(char *s, const char *t, int n)
{
  char *os;

  os = s;
  while (n-- > 0 && (*s++ = *t++) != 0)
    ;
  while (n-- > 0)
    *s++ = 0;
  return os;
}

// n이 양수이면 마지막 한 자리를 널 문자용으로 남겨 항상 문자열을 끝맺는다.
char *
safestrcpy(char *s, const char *t, int n)
{
  char *os;

  os = s;
  if (n <= 0)
    return os;
  while (--n > 0 && (*s++ = *t++) != 0)
    ;
  *s = 0;
  return os;
}

// 끝의 널 문자를 제외한 바이트 수를 센다.
int
strlen(const char *s)
{
  int n;

  for (n = 0; s[n]; n++)
    ;
  return n;
}
