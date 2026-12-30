// 호스트에서 실행되어 xv6의 초기 파일 시스템 이미지 fs.img를 만든다.
// kernel/fs.c가 이 이미지를 읽으므로 구조체와 블록 번호 계산식을 공유한다.

#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <assert.h>

#define stat xv6_stat // 호스트의 struct stat과 이름이 겹치지 않게 한다.
#include "kernel/types.h"
#include "kernel/fs.h"
#include "kernel/stat.h"
#include "kernel/param.h"

// 정적 검사를 지원하지 않는 환경에서는 조건이 거짓일 때
// case 값이 중복되게 해 컴파일을 막는다.
#ifndef static_assert
#define static_assert(a, b)                                                    \
  do {                                                                         \
    switch (0)                                                                 \
    case 0:                                                                    \
    case (a):;                                                                 \
  } while (0)
#endif

#define NINODES 200

// 낮은 블록 번호부터 부트 블록, 슈퍼블록, 로그, 아이노드,
// 할당 비트맵, 데이터 블록 순서로 놓는다.

int nbitmap = FSSIZE / BPB + 1;
int ninodeblocks = NINODES / IPB + 1;
int nlog = LOGBLOCKS + 1; // 로그 헤더 한 블록과 데이터 블록들
int nmeta;                // 데이터 영역 앞의 메타데이터 블록 수
int nblocks;              // 파일 내용에 쓸 수 있는 블록 수

int fsfd;
struct superblock sb;
char zeroes[BSIZE];
uint freeinode = 1;
uint freeblock;

void balloc(int);
void wsect(uint, void *);
void winode(uint, struct dinode *);
void rinode(uint inum, struct dinode *ip);
void rsect(uint sec, void *buf);
uint ialloc(ushort type);
void iappend(uint inum, void *p, int n);
void die(const char *);

// 16비트 값을 xv6가 읽는 리틀 엔디언 순서로 배치한다.
ushort
xshort(ushort x)
{
  ushort y;
  uchar *a = (uchar *)&y;
  a[0] = x;
  a[1] = x >> 8;
  return y;
}

// 32비트 값도 가장 낮은 바이트부터 차례로 기록한다.
uint
xint(uint x)
{
  uint y;
  uchar *a = (uchar *)&y;
  a[0] = x;
  a[1] = x >> 8;
  a[2] = x >> 16;
  a[3] = x >> 24;
  return y;
}

// 이미지의 배치를 계산하고 루트 디렉터리를 만든 뒤
// 인자로 받은 파일을 그 안에 넣는다.
int
main(int argc, char *argv[])
{
  int i, cc, fd;
  uint rootino, inum, off;
  struct dirent de;
  char buf[BSIZE];
  struct dinode din;

  static_assert(sizeof(int) == 4, "Integers must be 4 bytes!");

  if (argc < 2) {
    fprintf(stderr, "Usage: mkfs fs.img files...\n");
    exit(1);
  }

  // 아이노드나 디렉터리 항목 하나가 두 블록에 걸치지 않는 형식이어야 한다.
  assert((BSIZE % sizeof(struct dinode)) == 0);
  assert((BSIZE % sizeof(struct dirent)) == 0);

  fsfd = open(argv[1], O_RDWR | O_CREAT | O_TRUNC, 0666);
  if (fsfd < 0)
    die(argv[1]);

  // 이 도구의 주소 단위는 BSIZE바이트다.
  // 처음 두 블록은 부트 블록과 슈퍼블록이다.
  nmeta = 2 + nlog + ninodeblocks + nbitmap;
  nblocks = FSSIZE - nmeta;

  sb.magic = FSMAGIC;
  sb.size = xint(FSSIZE);
  sb.nblocks = xint(nblocks);
  sb.ninodes = xint(NINODES);
  sb.nlog = xint(nlog);
  sb.logstart = xint(2);
  sb.inodestart = xint(2 + nlog);
  sb.bmapstart = xint(2 + nlog + ninodeblocks);

  printf(
    "nmeta %d (boot, super, log blocks %u, inode blocks %u, bitmap blocks %u) blocks %d total %d\n",
    nmeta, nlog, ninodeblocks, nbitmap, nblocks, FSSIZE);

  freeblock = nmeta; // 메타데이터 바로 다음이 첫 데이터 블록이다.

  // 빈 아이노드와 미사용 비트가 모두 0이 되도록 이미지 전체를 먼저 지운다.
  for (i = 0; i < FSSIZE; i++)
    wsect(i, zeroes);

  memset(buf, 0, sizeof(buf));
  memmove(buf, &sb, sizeof(sb));
  wsect(1, buf);

  // 루트의 부모는 루트 자신이므로 .과 .. 모두 같은 아이노드 번호를 쓴다.
  rootino = ialloc(T_DIR);
  assert(rootino == ROOTINO);

  bzero(&de, sizeof(de));
  de.inum = xshort(rootino);
  strcpy(de.name, ".");
  iappend(rootino, &de, sizeof(de));

  bzero(&de, sizeof(de));
  de.inum = xshort(rootino);
  strcpy(de.name, "..");
  iappend(rootino, &de, sizeof(de));

  for (i = 2; i < argc; i++) {
    // 호스트 경로에서 user/를 떼고 루트 디렉터리에 넣을 이름을 구한다.
    char *shortname;
    if (strncmp(argv[i], "user/", 5) == 0)
      shortname = argv[i] + 5;
    else
      shortname = argv[i];

    assert(index(shortname, '/') == 0);

    if ((fd = open(argv[i], 0)) < 0)
      die(argv[i]);

    // 호스트의 rm, cat과 구별하기 위해 빌드한 프로그램은 _rm,
    // _cat처럼 이름을 짓는다.
    // xv6 이미지 안에는 앞의 밑줄을 뺀 rm, cat으로 등록한다.
    if (shortname[0] == '_')
      shortname += 1;

    assert(strlen(shortname) <= DIRSIZ);

    inum = ialloc(T_FILE);

    bzero(&de, sizeof(de));
    de.inum = xshort(inum);
    strncpy(de.name, shortname, DIRSIZ);
    iappend(rootino, &de, sizeof(de));

    while ((cc = read(fd, buf, sizeof(buf))) > 0)
      iappend(inum, buf, cc);

    close(fd);
  }

  // 루트 디렉터리의 크기를 다음 블록 경계까지 늘린다.
  // 아이노드 번호가 0인 나머지 항목은 빈 칸으로 쓰인다.
  rinode(rootino, &din);
  off = xint(din.size);
  off = ((off / BSIZE) + 1) * BSIZE;
  din.size = xint(off);
  winode(rootino, &din);

  balloc(freeblock);

  exit(0);
}

// 이미지에서 sec번 블록의 시작 위치를 찾아 한 블록 전체를 쓴다.
void
wsect(uint sec, void *buf)
{
  if (lseek(fsfd, sec * BSIZE, 0) != sec * BSIZE)
    die("lseek");
  if (write(fsfd, buf, BSIZE) != BSIZE)
    die("write");
}

// 같은 블록을 공유하는 다른 아이노드를 보존하려고
// 먼저 읽은 뒤 해당 칸만 교체한다.
void
winode(uint inum, struct dinode *ip)
{
  char buf[BSIZE];
  uint bn;
  struct dinode *dip;

  bn = IBLOCK(inum, sb);
  rsect(bn, buf);
  dip = ((struct dinode *)buf) + (inum % IPB);
  *dip = *ip;
  wsect(bn, buf);
}

// 블록 번호는 IBLOCK으로, 그 안의 아이노드 위치는 IPB로 나눈 나머지로 구한다.
void
rinode(uint inum, struct dinode *ip)
{
  char buf[BSIZE];
  uint bn;
  struct dinode *dip;

  bn = IBLOCK(inum, sb);
  rsect(bn, buf);
  dip = ((struct dinode *)buf) + (inum % IPB);
  *ip = *dip;
}

// 이미지의 sec번 블록을 읽는다. 한 블록을 모두 읽지 못하면
// 이미지 작성을 중단한다.
void
rsect(uint sec, void *buf)
{
  if (lseek(fsfd, sec * BSIZE, 0) != sec * BSIZE)
    die("lseek");
  if (read(fsfd, buf, BSIZE) != BSIZE)
    die("read");
}

// 새 이미지는 빈 상태에서 차례로 채우므로
// 다음 아이노드 번호를 바로 배정할 수 있다.
uint
ialloc(ushort type)
{
  uint inum = freeinode++;
  struct dinode din;

  bzero(&din, sizeof(din));
  din.type = xshort(type);
  din.nlink = xshort(1);
  din.size = xint(0);
  winode(inum, &din);
  return inum;
}

// 앞에서부터 연속으로 할당한 used개 블록의 비트를 켠다.
// 현재 크기에서는 비트맵 한 블록에 들어간다.
void
balloc(int used)
{
  uchar buf[BSIZE];
  int i;

  printf("balloc: first %d blocks have been allocated\n", used);
  assert(used < BPB);
  bzero(buf, BSIZE);
  for (i = 0; i < used; i++) {
    buf[i / 8] = buf[i / 8] | (0x1 << (i % 8));
  }
  printf("balloc: write bitmap block at sector %d\n", sb.bmapstart);
  wsect(sb.bmapstart, buf);
}

#define min(a, b) ((a) < (b) ? (a) : (b))

// 기존 파일 끝에 n바이트를 덧붙인다.
// fbn은 파일 안의 순번이고 x는 실제 이미지의 블록 번호다.
void
iappend(uint inum, void *xp, int n)
{
  char *p = (char *)xp;
  uint fbn, off, n1;
  struct dinode din;
  char buf[BSIZE];
  uint indirect[NINDIRECT];
  uint x;

  rinode(inum, &din);
  off = xint(din.size);
  // printf("append inum %d at off %d sz %d\n", inum, off, n);
  while (n > 0) {
    fbn = off / BSIZE;
    assert(fbn < MAXFILE);
    // 직접 블록은 아이노드 안에 번호를 저장한다.
    if (fbn < NDIRECT) {
      if (xint(din.addrs[fbn]) == 0) {
        din.addrs[fbn] = xint(freeblock++);
      }
      x = xint(din.addrs[fbn]);
    } else {
      // 직접 블록을 다 썼으면 블록 번호들을 모아 둘 간접 블록부터 마련한다.
      if (xint(din.addrs[NDIRECT]) == 0) {
        din.addrs[NDIRECT] = xint(freeblock++);
      }
      rsect(xint(din.addrs[NDIRECT]), (char *)indirect);
      if (indirect[fbn - NDIRECT] == 0) {
        indirect[fbn - NDIRECT] = xint(freeblock++);
        wsect(xint(din.addrs[NDIRECT]), (char *)indirect);
      }
      x = xint(indirect[fbn - NDIRECT]);
    }
    // 첫 블록이 일부 채워져 있을 수 있으므로 남은 공간까지만
    // 복사하고 다음 블록으로 넘어간다.
    n1 = min(n, (fbn + 1) * BSIZE - off);
    rsect(x, buf);
    bcopy(p, buf + off - (fbn * BSIZE), n1);
    wsect(x, buf);
    n -= n1;
    off += n1;
    p += n1;
  }
  din.size = xint(off);
  winode(inum, &din);
}

// 실패한 호스트 연산의 원인을 출력하고 오류 상태로 끝낸다.
void
die(const char *s)
{
  perror(s);
  exit(1);
}
