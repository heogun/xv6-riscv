// 파일 시스템을 아래에서 위로 따라가면 다섯 계층이 있다.
//   1. 블록 할당기가 비트맵으로 빈 공간을 관리한다.
//   2. 로그(log.c)가 여러 블록의 변경을 묶어 장애 후 복구한다.
//   3. 아이노드가 파일의 속성과 데이터 블록을 관리한다.
//   4. 디렉터리가 이름을 아이노드 번호에 연결한다.
//   5. 경로 탐색이 디렉터리를 차례로 따라가 최종 아이노드를 찾는다.
// 시스템 호출 계층(sysfile.c)은 이 함수들을 조합해 파일 연산을 구현한다.

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "stat.h"
#include "spinlock.h"
#include "proc.h"
#include "sleeplock.h"
#include "fs.h"
#include "buf.h"
#include "file.h"

#define min(a, b) ((a) < (b) ? (a) : (b))
// 슈퍼블록은 장치마다 필요하지만 xv6는 파일 시스템 장치를 하나만 쓴다.
struct superblock sb;

// 부트 블록 바로 다음인 1번 블록에서 디스크 배치 정보를 읽는다.
static void
readsb(int dev, struct superblock *sb)
{
  struct buf *bp;

  bp = bread(dev, 1);
  memmove(sb, bp->data, sizeof(*sb));
  brelse(bp);
}

// 파일 시스템 형식을 확인한 뒤 로그를 먼저 복구한다.
// 복구된 링크 수를 기준으로 주인 없는 아이노드를 찾아 회수한다.
void
fsinit(int dev)
{
  readsb(dev, &sb);
  if (sb.magic != FSMAGIC)
    panic("invalid file system");
  initlog(dev, &sb);
  ireclaim(dev);
}

// 새로 할당한 블록에 이전 파일의 내용이 남지 않도록 0으로 채워 로그에 등록한다.
static void
bzero(int dev, int bno)
{
  struct buf *bp;

  bp = bread(dev, bno);
  memset(bp->data, 0, BSIZE);
  log_write(bp);
  brelse(bp);
}

// 블록 할당과 해제

// 비트맵에서 비어 있는 블록을 찾아 사용 표시를 하고 내용을 지운다.
// 공간이 없으면 데이터 블록으로 쓸 수 없는 번호인 0을 반환한다.
static uint
balloc(uint dev)
{
  int b, bi, m;
  struct buf *bp;

  bp = 0;
  // b는 이번 비트맵 블록의 첫 디스크 블록 번호, bi는 그 안의 비트 위치다.
  for (b = 0; b < sb.size; b += BPB) {
    bp = bread(dev, BBLOCK(b, sb));
    for (bi = 0; bi < BPB && b + bi < sb.size; bi++) {
      m = 1 << (bi % 8);
      if ((bp->data[bi / 8] & m) == 0) { // 0이면 빈 블록이다.
        bp->data[bi / 8] |= m;           // 해당 비트만 1로 바꾼다.
        log_write(bp);
        brelse(bp);
        bzero(dev, b + bi);
        return b + bi;
      }
    }
    brelse(bp);
  }
  printk("balloc: out of blocks\n");
  return 0;
}

// 블록에 대응하는 비트를 지운다. 이미 0이면 같은 블록을 두 번 해제한 오류다.
static void
bfree(int dev, uint b)
{
  struct buf *bp;
  int bi, m;

  bp = bread(dev, BBLOCK(b, sb));
  bi = b % BPB;
  m = 1 << (bi % 8);
  if ((bp->data[bi / 8] & m) == 0)
    panic("freeing free block");
  bp->data[bi / 8] &= ~m;
  log_write(bp);
  brelse(bp);
}

// 아이노드는 이름을 제외한 파일 정보를 담는다. 이름은 디렉터리에 저장한다.
// 디스크의 dinode에는 종류, 크기, 링크 수, 블록 번호가 들어 있다.
// sb.inodestart부터 순서대로 배치하므로
// 아이노드 번호로 디스크 위치를 계산할 수 있다.

// 메모리에서는 여러 프로세스가 같은 (dev, inum)에 대해 하나의 inode를 공유한다.
// 다음 값들은 서로 다른 질문에 답한다.
//   type   디스크에서 할당된 아이노드인가? 0이면 다시 할당할 수 있다.
//   nlink  파일 시스템에서 이 아이노드로 연결되는 링크가 몇 개인가?
//   ref    열린 파일이나 작업 디렉터리 등이 이 메모리 항목을 몇 번 참조하는가?
//   valid  디스크에서 읽은 속성이 메모리에 준비됐는가?
// 마지막 이름이 지워져도 열린 파일의 참조가 남아 있으면 데이터는 유지된다.

// 일반적인 사용 순서는 iget → ilock → 내용 접근 → iunlock → iput이다.
// iget은 참조를 얻어 항목의 재사용을 막고, ilock은 내용을 독점할 때만 사용한다.
// 둘을 나누면 파일을 열어 둔 동안에도 다른 프로세스가 같은 파일을 읽을 수 있다.
// 또한 경로 탐색 중 다음 아이노드의 참조를 얻은 뒤 현재 잠금을 먼저 풀 수 있다.

// itable.lock은 테이블의 칸을 배정하고 ref, dev, inum을 보호하는 스핀락이다.
// ip->lock은 valid, size, type 등의 속성과 파일 내용을 보호하는 슬립락이다.
// 여러 단계를 한 번에 처리할 수 있도록 아래 함수 중
// 상당수는 호출자가 잠금을 잡는다.

struct {
  struct spinlock lock;
  struct inode inode[NINODE];
} itable;

// 테이블 전체의 스핀락과 아이노드별 슬립락을 준비한다.
void
iinit()
{
  int i = 0;

  initlock(&itable.lock, "itable");
  for (i = 0; i < NINODE; i++) {
    initsleeplock(&itable.inode[i].lock, "inode");
  }
}

static struct inode *iget(uint dev, uint inum);

// 디스크에서 type이 0인 아이노드를 찾아 요청한 종류로 할당한다.
// 참조는 있지만 잠기지 않은 아이노드를 반환한다. 빈 칸이 없으면 0을 반환한다.
struct inode *
ialloc(uint dev, short type)
{
  int inum;
  struct buf *bp;
  struct dinode *dip;

  for (inum = 1; inum < sb.ninodes; inum++) {
    bp = bread(dev, IBLOCK(inum, sb));
    dip = (struct dinode *)bp->data + inum % IPB;
    if (dip->type == 0) { // 아직 할당되지 않은 아이노드
      memset(dip, 0, sizeof(*dip));
      dip->type = type;
      log_write(bp); // 할당 사실을 로그에 기록한다.
      brelse(bp);
      return iget(dev, inum);
    }
    brelse(bp);
  }
  printk("ialloc: no inodes\n");
  return 0;
}

// 메모리에서 바꾼 영구 속성을 해당 디스크 블록에 복사하고 로그에 등록한다.
// 디스크에 저장되는 필드를 바꾼 호출자는 ip->lock을
// 잡은 채 이 함수를 호출해야 한다.
void
iupdate(struct inode *ip)
{
  struct buf *bp;
  struct dinode *dip;

  bp = bread(ip->dev, IBLOCK(ip->inum, sb));
  dip = (struct dinode *)bp->data + ip->inum % IPB;
  dip->type = ip->type;
  dip->major = ip->major;
  dip->minor = ip->minor;
  dip->nlink = ip->nlink;
  dip->size = ip->size;
  memmove(dip->addrs, ip->addrs, sizeof(ip->addrs));
  log_write(bp);
  brelse(bp);
}

// (dev, inum)에 해당하는 메모리 항목의 참조를 얻는다.
// 여기서는 아이노드 내용을 읽거나 잠그지 않는다. 첫 접근 때 ilock()이 읽는다.
static struct inode *
iget(uint dev, uint inum)
{
  struct inode *ip, *empty;

  acquire(&itable.lock);

  // 이미 사용 중인 항목이면 같은 구조체의 참조 수만 늘린다.
  empty = 0;
  for (ip = &itable.inode[0]; ip < &itable.inode[NINODE]; ip++) {
    if (ip->ref > 0 && ip->dev == dev && ip->inum == inum) {
      ip->ref++;
      release(&itable.lock);
      return ip;
    }
    if (empty == 0 && ip->ref == 0) // 첫 빈 칸을 기억한다.
      empty = ip;
  }

  // 일치하는 항목이 없어 빈 칸을 재사용한다. 이전 속성은 무효로 표시한다.
  if (empty == 0)
    panic("iget: no inodes");

  ip = empty;
  ip->dev = dev;
  ip->inum = inum;
  ip->ref = 1;
  ip->valid = 0;
  release(&itable.lock);

  return ip;
}

// 기존 아이노드의 참조 수를 하나 늘리고 같은 포인터를 반환한다.
struct inode *
idup(struct inode *ip)
{
  acquire(&itable.lock);
  ip->ref++;
  release(&itable.lock);
  return ip;
}

// 아이노드 내용을 잠근다. 아직 유효하지 않으면 디스크에서 한 번 읽어 채운다.
void
ilock(struct inode *ip)
{
  struct buf *bp;
  struct dinode *dip;

  if (ip == 0 || ip->ref < 1)
    panic("ilock");

  acquiresleep(&ip->lock);

  if (ip->valid == 0) {
    bp = bread(ip->dev, IBLOCK(ip->inum, sb));
    dip = (struct dinode *)bp->data + ip->inum % IPB;
    ip->type = dip->type;
    ip->major = dip->major;
    ip->minor = dip->minor;
    ip->nlink = dip->nlink;
    ip->size = dip->size;
    memmove(ip->addrs, dip->addrs, sizeof(ip->addrs));
    brelse(bp);
    ip->valid = 1;
    if (ip->type == 0)
      panic("ilock: no type");
  }
}

// 참조는 그대로 둔 채 아이노드 내용에 대한 독점 접근만 끝낸다.
void
iunlock(struct inode *ip)
{
  if (ip == 0 || !holdingsleep(&ip->lock) || ip->ref < 1)
    panic("iunlock");

  releasesleep(&ip->lock);
}

// 디스크상의 type을 0으로 만들어 이 번호를 다시 할당할 수 있게 한다.
static void
ifree(uint dev, uint inum)
{
  struct buf *bp = bread(dev, IBLOCK(inum, sb));
  struct dinode *dip = (struct dinode *)bp->data + inum % IPB;
  dip->type = 0;
  log_write(bp);
  brelse(bp);
}

// 메모리 참조 하나를 놓는다. 마지막 참조이면서 링크도 없으면
// 데이터와 아이노드를 회수한다.
// 디스크 쓰기가 발생할 수 있으므로 iput()은 항상 트랜잭션 안에서 호출한다.
void
iput(struct inode *ip)
{
  acquire(&itable.lock);

  // ref가 0이 되는 순간 다른 하트의 iget()이 이 칸을 다른 파일에 쓸 수 있다.
  // 나중에 디스크 아이노드를 해제할 때 쓸 장치와 번호를 지금 복사해 둔다.
  int last = (ip->ref == 1 && ip->valid && ip->nlink == 0);
  uint dev = ip->dev, inum = ip->inum;

  if (last) {
    // 유일한 참조이므로 다른 프로세스가 이 슬립락을 보유하고 있을 수 없다.
    acquiresleep(&ip->lock);
    release(&itable.lock);

    itrunc(ip); // 데이터만 해제하고 디스크의 type은 유지한다.
    ip->valid = 0;

    releasesleep(&ip->lock);

    acquire(&itable.lock);
  }

  ip->ref--;
  release(&itable.lock);

  if (last)
    ifree(dev, inum); // 이제 디스크의 번호도 다시 쓸 수 있다.
}

// 잠금을 먼저 풀고 참조를 놓는 두 단계를 묶는다.
void
iunlockput(struct inode *ip)
{
  iunlock(ip);
  iput(ip);
}

// 부팅 중 링크가 끊긴 채 남아 있는 아이노드를 찾는다. 재부팅 전의 열린 파일은
// 사라졌으므로 유효한 참조를 하나 만들었다가 iput()으로
// 놓아 정상 해제 경로를 따른다.
void
ireclaim(int dev)
{
  for (int inum = 1; inum < sb.ninodes; inum++) {
    struct inode *ip = 0;
    struct buf *bp = bread(dev, IBLOCK(inum, sb));
    struct dinode *dip = (struct dinode *)bp->data + inum % IPB;
    if (dip->type != 0 && dip->nlink == 0) { // 할당됐지만 링크가 없는 아이노드
      printk("ireclaim: orphaned inode %d\n", inum);
      ip = iget(dev, inum);
    }
    brelse(bp);
    if (ip) {
      begin_op();
      ilock(ip);
      iunlock(ip);
      iput(ip);
      end_op();
    }
  }
}

// 파일의 논리 블록 번호와 디스크 블록 번호를 연결한다.
// 처음 NDIRECT개는 addrs에 직접 저장한다. 그 뒤 NINDIRECT개는
// addrs[NDIRECT]가 가리키는 간접 블록 안에서 찾는다.

// 파일의 bn번째 블록이 있는 디스크 블록 번호를 반환한다.
// 필요한 블록이 없으면 새로 할당하고, 남은 공간이 없으면 0을 반환한다.
static uint
bmap(struct inode *ip, uint bn)
{
  uint addr, *a;
  struct buf *bp;

  if (bn < NDIRECT) {
    if ((addr = ip->addrs[bn]) == 0) {
      addr = balloc(ip->dev);
      if (addr == 0)
        return 0;
      ip->addrs[bn] = addr;
    }
    return addr;
  }
  // 직접 블록 수를 빼면 간접 블록 안에서 사용할 인덱스가 된다.
  bn -= NDIRECT;

  if (bn < NINDIRECT) {
    // 간접 블록 자체를 먼저 확보한 다음 그 안에서 데이터 블록 번호를 찾는다.
    if ((addr = ip->addrs[NDIRECT]) == 0) {
      addr = balloc(ip->dev);
      if (addr == 0)
        return 0;
      ip->addrs[NDIRECT] = addr;
    }
    bp = bread(ip->dev, addr);
    a = (uint *)bp->data;
    if ((addr = a[bn]) == 0) {
      addr = balloc(ip->dev);
      if (addr) {
        a[bn] = addr;
        log_write(bp);
      }
    }
    brelse(bp);
    return addr;
  }

  panic("bmap: out of range");
}

// ip->lock을 잡은 채 파일 크기를 0으로 줄인다. 아이노드와 이름은 유지한다.
void
itrunc(struct inode *ip)
{
  int i, j;
  struct buf *bp;
  uint *a;

  for (i = 0; i < NDIRECT; i++) {
    if (ip->addrs[i]) {
      bfree(ip->dev, ip->addrs[i]);
      ip->addrs[i] = 0;
    }
  }

  // 간접 블록에 기록된 데이터 블록을 모두 해제한 뒤
  // 번호가 담긴 간접 블록을 해제한다.
  if (ip->addrs[NDIRECT]) {
    bp = bread(ip->dev, ip->addrs[NDIRECT]);
    a = (uint *)bp->data;
    for (j = 0; j < NINDIRECT; j++) {
      if (a[j])
        bfree(ip->dev, a[j]);
    }
    brelse(bp);
    bfree(ip->dev, ip->addrs[NDIRECT]);
    ip->addrs[NDIRECT] = 0;
  }

  ip->size = 0;
  iupdate(ip);
}

// 잠근 아이노드에서 사용자에게 공개할 파일 속성만 stat 구조체로 복사한다.
void
stati(struct inode *ip, struct stat *st)
{
  st->dev = ip->dev;
  st->ino = ip->inum;
  st->type = ip->type;
  st->nlink = ip->nlink;
  st->size = ip->size;
}

// 잠근 아이노드의 off부터 최대 n바이트를 읽는다. 파일 끝에서 멈춘다.
// user_dst가 참이면 dst는 사용자 가상 주소이고, 아니면 커널 주소다.
int
readi(struct inode *ip, int user_dst, uint64 dst, uint off, uint n)
{
  uint tot, m;
  struct buf *bp;

  if (off > ip->size || off + n < off)
    return 0;
  if (off + n > ip->size)
    n = ip->size - off;

  for (tot = 0; tot < n; tot += m, off += m, dst += m) {
    uint addr = bmap(ip, off / BSIZE);
    if (addr == 0)
      break;
    bp = bread(ip->dev, addr);
    // 남은 요청량과 이 블록 끝까지의 길이 중 작은 쪽만 복사한다.
    m = min(n - tot, BSIZE - off % BSIZE);
    if (either_copyout(user_dst, dst, bp->data + (off % BSIZE), m) == -1) {
      brelse(bp);
      tot = -1;
      break;
    }
    brelse(bp);
  }
  return tot;
}

// 잠근 아이노드의 off부터 데이터를 쓴다.
// user_src가 참이면 사용자 주소에서 읽는다.
// 파일 끝을 건너뛰거나 최대 크기를 넘는 요청은 거부한다.
// 도중에 실패하면 요청한 n보다 적은 바이트 수가 반환될 수 있다.
int
writei(struct inode *ip, int user_src, uint64 src, uint off, uint n)
{
  uint tot, m;
  struct buf *bp;

  if (off > ip->size || off + n < off)
    return -1;
  if (off + n > MAXFILE * BSIZE)
    return -1;

  for (tot = 0; tot < n; tot += m, off += m, src += m) {
    uint addr = bmap(ip, off / BSIZE);
    if (addr == 0)
      break;
    bp = bread(ip->dev, addr);
    m = min(n - tot, BSIZE - off % BSIZE);
    if (either_copyin(bp->data + (off % BSIZE), user_src, src, m) == -1) {
      // 복사 도중 실패해도 블록의 앞부분이 바뀌었을 수 있으므로 로그에 남긴다.
      log_write(bp);
      brelse(bp);
      break;
    }
    log_write(bp);
    brelse(bp);
  }

  if (off > ip->size)
    ip->size = off;

  // 크기가 같아도 bmap()이 새 블록 번호를 추가했을 수 있으므로
  // 아이노드를 갱신한다.
  iupdate(ip);

  return tot;
}

// 디렉터리 항목의 이름은 널 문자 없이 끝날 수 있어 DIRSIZ바이트까지만 비교한다.

int
namecmp(const char *s, const char *t)
{
  return strncmp(s, t, DIRSIZ);
}

// 잠긴 디렉터리에서 이름을 찾아 대상 아이노드의 참조를 반환한다.
// poff가 주어지면 항목을 다시 쓸 수 있도록
// 디렉터리 안의 바이트 위치를 저장한다.
struct inode *
dirlookup(struct inode *dp, char *name, uint *poff)
{
  uint off, inum;
  struct dirent de;

  if (dp->type != T_DIR)
    panic("dirlookup not DIR");

  for (off = 0; off < dp->size; off += sizeof(de)) {
    if (readi(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
      panic("dirlookup read");
    if (de.inum == 0)
      continue;
    if (namecmp(name, de.name) == 0) {
      // 현재 디렉터리 자신을 가리키는 점(.)일 수도 있으므로
      // 여기서 대상을 다시 잠그지 않는다.
      if (poff)
        *poff = off;
      inum = de.inum;
      return iget(dp->dev, inum);
    }
  }

  return 0;
}

// 디렉터리 dp에 이름과 아이노드 번호를 연결하는 항목을 쓴다.
// 성공하면 0, 중복된 이름이거나 공간이 부족하면 -1을 반환한다.
int
dirlink(struct inode *dp, char *name, uint inum)
{
  int off;
  struct dirent de;
  struct inode *ip;

  // 같은 이름이 이미 있다면 조회하면서 얻은 참조를 놓고 실패한다.
  if ((ip = dirlookup(dp, name, 0)) != 0) {
    iput(ip);
    return -1;
  }

  // 지워진 항목을 재사용하고, 빈자리가 없으면 디렉터리 끝에 추가한다.
  for (off = 0; off < dp->size; off += sizeof(de)) {
    if (readi(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
      panic("dirlink read");
    if (de.inum == 0)
      break;
  }

  strncpy(de.name, name, DIRSIZ);
  de.inum = inum;
  if (writei(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
    return -1;

  return 0;
}

// 경로 탐색

// 경로의 다음 구성 요소를 name에 복사하고
// 남은 경로를 가리키는 포인터를 반환한다.
// 구분자 /가 연달아 나와도 모두 건너뛴다. 예를 들어 "///a//bb"에서 name은 "a",
// 남은 경로는 "bb"다. 마지막 이름까지 읽으면 빈 문자열을 가리킨다.
// 처음부터 꺼낼 이름이 없으면 포인터 0을 반환한다.
static char *
skipelem(char *path, char *name)
{
  char *s;
  int len;

  while (*path == '/')
    path++;
  if (*path == 0)
    return 0;
  s = path;
  while (*path != '/' && *path != 0)
    path++;
  len = path - s;
  if (len >= DIRSIZ)
    memmove(name, s, DIRSIZ);
  else {
    memmove(name, s, len);
    name[len] = 0;
  }
  while (*path == '/')
    path++;
  return path;
}

// 절대 경로는 루트에서, 상대 경로는 현재 작업 디렉터리에서 출발한다.
// nameiparent가 참이면 마지막 이름을 name에 남기고 부모의 참조를 반환한다.
// 탐색 중 iput()을 호출하므로 트랜잭션 안에서 실행해야 한다.
static struct inode *
namex(char *path, int nameiparent, char *name)
{
  struct inode *ip, *next;

  if (*path == '/')
    ip = iget(ROOTDEV, ROOTINO);
  else
    ip = idup(myproc()->cwd);

  while ((path = skipelem(path, name)) != 0) {
    ilock(ip);
    if (ip->type != T_DIR) {
      iunlockput(ip);
      return 0;
    }
    if (ip->nlink == 0) {
      iunlockput(ip);
      return 0;
    }
    if (nameiparent && *path == '\0') {
      // 마지막 이름을 찾기 직전에 멈춰 부모 디렉터리를 돌려준다.
      iunlock(ip);
      return ip;
    }
    if ((next = dirlookup(ip, name, 0)) == 0) {
      iunlockput(ip);
      return 0;
    }
    // 다음 아이노드를 잠그기 전에 현재 디렉터리의 잠금과 참조를 놓는다.
    iunlockput(ip);
    ip = next;
  }
  if (nameiparent) {
    iput(ip);
    return 0;
  }
  return ip;
}

// 경로의 마지막 항목까지 따라가 잠기지 않은 아이노드 참조를 얻는다.
struct inode *
namei(char *path)
{
  char name[DIRSIZ];
  return namex(path, 0, name);
}

// 생성과 삭제를 위해 부모 디렉터리와 그 안에서 사용할 마지막 이름을 얻는다.
struct inode *
nameiparent(char *path, char *name)
{
  return namex(path, 1, name);
}
