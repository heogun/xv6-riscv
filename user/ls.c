#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fs.h"
#include "kernel/fcntl.h"

// 경로의 마지막 이름만 뽑아 열 너비를 맞춘다.
// 짧은 이름용 정적 버퍼는 호출마다 재사용한다.
char *
fmtname(char *path)
{
  static char buf[DIRSIZ + 1];
  char *p;

  // 뒤에서부터 마지막 /를 찾아 그 다음 글자를 이름의 시작으로 삼는다.
  for (p = path + strlen(path); p >= path && *p != '/'; p--)
    ;
  p++;

  // 짧은 이름만 오른쪽을 공백으로 채운다.
  if (strlen(p) >= DIRSIZ)
    return p;
  memmove(buf, p, strlen(p));
  memset(buf + strlen(p), ' ', DIRSIZ - strlen(p));
  buf[sizeof(buf) - 1] = '\0';
  return buf;
}

// 파일과 장치는 자체 속성을 출력한다.
// 디렉터리라면 각 항목의 경로를 만들어 속성을 조회한다.
void
ls(char *path)
{
  char buf[512], *p;
  int fd;
  struct dirent de;
  struct stat st;

  if ((fd = open(path, O_RDONLY)) < 0) {
    fprintf(2, "ls: cannot open %s\n", path);
    return;
  }

  if (fstat(fd, &st) < 0) {
    fprintf(2, "ls: cannot stat %s\n", path);
    close(fd);
    return;
  }

  switch (st.type) {
  case T_DEVICE:
  case T_FILE:
    printf("%s %d %d %d\n", fmtname(path), st.type, st.ino, (int)st.size);
    break;

  case T_DIR:
    if (strlen(path) + 1 + DIRSIZ + 1 > sizeof buf) {
      printf("ls: path too long\n");
      break;
    }
    strcpy(buf, path);
    p = buf + strlen(buf);
    *p++ = '/';
    // 디렉터리도 파일이므로 고정 길이의 dirent 단위로 읽을 수 있다.
    // 번호 0은 빈 칸이다.
    while (read(fd, &de, sizeof(de)) == sizeof(de)) {
      if (de.inum == 0)
        continue;
      // 디스크의 이름이 DIRSIZ바이트를 꽉 채웠을 수 있어
      // 끝에 널 문자를 직접 붙인다.
      memmove(p, de.name, DIRSIZ);
      p[DIRSIZ] = 0;
      if (stat(buf, &st) < 0) {
        printf("ls: cannot stat %s\n", buf);
        continue;
      }
      printf("%s %d %d %d\n", fmtname(buf), st.type, st.ino, (int)st.size);
    }
    break;
  }
  close(fd);
}

// 인자가 없으면 현재 디렉터리, 있으면 지정한 경로들을 차례로 나열한다.
int
main(int argc, char *argv[])
{
  int i;

  if (argc < 2) {
    ls(".");
    exit(0);
  }
  for (i = 1; i < argc; i++)
    ls(argv[i]);
  exit(0);
}
