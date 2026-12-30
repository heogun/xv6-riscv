// 버퍼 캐시는 디스크 블록마다 메모리 사본 하나를 공유한다.
// 같은 블록을 다시 읽는 비용을 줄이고, 여러 프로세스가 수정할 때 순서를 정한다.

// bcache.lock은 목록과 참조 수를, 각 버퍼의 슬립락은 블록 내용을 보호한다.
// bread()로 잠긴 버퍼를 얻어 사용하고 brelse()로 돌려준다.
// 파일 시스템의 변경은 log_write()로 등록한다.
// 로그 계층이 bwrite()로 디스크에 쓴다.
// brelse() 뒤에는 버퍼가 다른 블록에 재사용될 수 있어 더 이상 접근하면 안 된다.

#include "types.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "riscv.h"
#include "defs.h"
#include "fs.h"
#include "buf.h"

struct {
  struct spinlock lock;
  struct buf buf[NBUF];

  // head를 기준으로 모든 버퍼를 원형으로 연결한다.
  // head.next 쪽이 최근에 사용한 버퍼이고 head.prev 쪽이 가장 오래된 버퍼다.
  struct buf head;
} bcache;

// 캐시 전체의 스핀락과 버퍼별 슬립락을 초기화한다.
void
binit(void)
{
  struct buf *b;

  initlock(&bcache.lock, "bcache");

  // 빈 목록에 버퍼를 하나씩 앞쪽으로 끼워 넣는다.
  bcache.head.prev = &bcache.head;
  bcache.head.next = &bcache.head;
  for (b = bcache.buf; b < bcache.buf + NBUF; b++) {
    b->next = bcache.head.next;
    b->prev = &bcache.head;
    initsleeplock(&b->lock, "buffer");
    bcache.head.next->prev = b;
    bcache.head.next = b;
  }
}

// 장치 번호와 블록 번호가 일치하는 버퍼를 찾고,
// 없으면 재사용할 버퍼를 배정한다.
// 두 경우 모두 버퍼의 슬립락을 획득한 채로 반환한다.
static struct buf *
bget(uint dev, uint blockno)
{
  struct buf *b;

  acquire(&bcache.lock);

  // 검색부터 배정까지 캐시 잠금을 유지해 같은 블록에
  // 버퍼가 두 개 생기지 않게 한다.
  for (b = bcache.head.next; b != &bcache.head; b = b->next) {
    if (b->dev == dev && b->blockno == blockno) {
      // 먼저 참조를 확보하면 슬립락을 기다리는 동안에도
      // 이 버퍼가 재사용되지 않는다.
      b->refcnt++;
      release(&bcache.lock);
      acquiresleep(&b->lock);
      return b;
    }
  }

  // 목록 뒤에서부터 참조 수가 0인 버퍼를 고른다.
  // 이전 내용은 새 블록과 무관하므로
  // valid를 지워 bread()가 디스크에서 다시 읽게 한다.
  for (b = bcache.head.prev; b != &bcache.head; b = b->prev) {
    if (b->refcnt == 0) {
      b->dev = dev;
      b->blockno = blockno;
      b->valid = 0;
      b->refcnt = 1;
      release(&bcache.lock);
      acquiresleep(&b->lock);
      return b;
    }
  }
  panic("bget: no buffers");
}

// 잠긴 버퍼에 요청한 블록의 내용이 없을 때만 디스크를 읽는다.
struct buf *
bread(uint dev, uint blockno)
{
  struct buf *b;

  b = bget(dev, blockno);
  if (!b->valid) {
    virtio_disk_rw(b, 0);
    b->valid = 1;
  }
  return b;
}

// 버퍼 잠금을 보유한 채 내용을 디스크에 쓴다. 로그 계층에서 호출한다.
void
bwrite(struct buf *b)
{
  if (!holdingsleep(&b->lock))
    panic("bwrite");
  virtio_disk_rw(b, 1);
}

// 내용에 대한 독점 접근을 끝내고 참조를 하나 놓는다.
void
brelse(struct buf *b)
{
  if (!holdingsleep(&b->lock))
    panic("brelse");

  releasesleep(&b->lock);

  acquire(&bcache.lock);
  b->refcnt--;
  if (b->refcnt == 0) {
    // 마지막 참조가 사라졌으므로 최근 사용 목록의 맨 앞으로 옮긴다.
    b->next->prev = b->prev;
    b->prev->next = b->next;
    b->next = bcache.head.next;
    b->prev = &bcache.head;
    bcache.head.next->prev = b;
    bcache.head.next = b;
  }

  release(&bcache.lock);
}

// 로그가 커밋되기 전에 수정된 버퍼가 재사용되지 않도록 참조를 하나 더 잡는다.
void
bpin(struct buf *b)
{
  acquire(&bcache.lock);
  b->refcnt++;
  release(&bcache.lock);
}

// 디스크의 원래 위치에 쓰기를 마친 뒤 로그가 잡았던 참조를 놓는다.
void
bunpin(struct buf *b)
{
  acquire(&bcache.lock);
  b->refcnt--;
  release(&bcache.lock);
}
