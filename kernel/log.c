#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "buf.h"

// 파일 시스템의 여러 연산을 하나의 트랜잭션으로 묶어 디스크에 반영한다.
// begin_op()와 end_op() 사이에 있는 연산이 모두 끝나야 커밋을 시작한다.
// 덕분에 다른 연산이 절반만 끝난 상태를 함께 기록할 일이 없다.

// 디스크 로그의 첫 블록은 헤더다.
// 변경한 블록 수와 각 블록의 원래 위치를 담는다.
// 그 뒤에는 변경 후의 블록 전체를 순서대로 기록한다.
// 이 방식은 재실행 로그에 해당한다.
// 헤더가 기록되기 전에 멈추면 변경을 버리고, 그 뒤에
// 멈추면 같은 내용을 다시 복사한다.
// 복사 도중 다시 멈추더라도 같은 블록을 덮어쓰므로 결과는 같다.

// 메모리에서는 커밋할 블록 목록으로, 디스크에서는
// 복구할 블록 목록으로 사용한다.
struct logheader {
  int n;
  int block[LOGBLOCKS];
};

struct log {
  struct spinlock lock;
  int start;
  int outstanding; // 아직 end_op()에 도달하지 않은 연산 수
  int committing;  // 커밋 중에는 새 연산의 진입을 막는다.
  int dev;
  int ncommit;
  struct logheader lh;
};
struct log log;

static void recover_from_log(void);
static void commit();

// 슈퍼블록에서 로그 위치를 찾고 새 연산을 받기 전에 이전 트랜잭션을 복구한다.
void
initlog(int dev, struct superblock *sb)
{
  if (sizeof(struct logheader) >= BSIZE)
    panic("initlog: too big logheader");

  initlock(&log.lock, "log");
  log.start = sb->logstart;
  log.dev = dev;
  recover_from_log();
}

// 커밋된 로그의 각 블록을 헤더에 적힌 원래 디스크 위치로 복사한다.
static void
install_trans(int recovering)
{
  int tail;

  for (tail = 0; tail < log.lh.n; tail++) {
    if (recovering) {
      printk("recovering tail %d dst %d\n", tail, log.lh.block[tail]);
    }
    struct buf *lbuf = bread(log.dev, log.start + tail + 1); // 로그 사본
    struct buf *dbuf = bread(log.dev, log.lh.block[tail]);   // 원래 위치
    memmove(dbuf->data, lbuf->data, BSIZE);                  // 블록 전체 복사
    bwrite(dbuf);                                            // 원래 위치에 기록
    // 재부팅 후에는 이전 캐시가 사라졌으므로 해제할 고정 참조도 없다.
    if (recovering == 0)
      bunpin(dbuf);
    brelse(lbuf);
    brelse(dbuf);
  }
}

// 디스크의 첫 로그 블록에서 개수와 목적지 블록 번호들을 읽는다.
static void
read_head(void)
{
  struct buf *buf = bread(log.dev, log.start);
  struct logheader *lh = (struct logheader *)(buf->data);
  int i;
  log.lh.n = lh->n;
  for (i = 0; i < log.lh.n; i++) {
    log.lh.block[i] = lh->block[i];
  }
  brelse(buf);
}

// 메모리의 헤더를 디스크에 쓴다. 데이터 블록들을 쓴 뒤 개수가 0이 아닌
// 헤더를 기록하는 순간이 커밋 시점이다. 빈 헤더를 쓰면 복구할 일이 사라진다.
static void
write_head(void)
{
  struct buf *buf = bread(log.dev, log.start);
  struct logheader *hb = (struct logheader *)(buf->data);
  int i;
  hb->n = log.lh.n;
  for (i = 0; i < log.lh.n; i++) {
    hb->block[i] = log.lh.block[i];
  }
  bwrite(buf);
  brelse(buf);
}

// 부팅 때 헤더가 가리키는 변경을 모두 반영한 다음 로그를 비운다.
static void
recover_from_log(void)
{
  read_head();
  install_trans(1); // 헤더의 블록 수가 0이면 복사하지 않는다.
  log.lh.n = 0;
  write_head(); // 복구가 끝났음을 기록한다.
}

// 파일 시스템 연산을 시작하기 전에 최악의 경우에도
// 로그 공간이 충분한지 확인한다.
void
begin_op(void)
{
  acquire(&log.lock);
  while (1) {
    if (log.committing) {
      sleep_prepare(&log);
      release(&log.lock);
      sleep();
      acquire(&log.lock);
    } else if (log.lh.n + (log.outstanding + 1) * MAXOPBLOCKS > LOGBLOCKS) {
      // 진행 중인 연산과 새 연산이 각각 MAXOPBLOCKS를 더 쓸 수 있다고 가정한다.
      // 현재 기록한 블록과 이 예약량이 한도를 넘으면 공간이 날 때까지 기다린다.
      sleep_prepare(&log);
      release(&log.lock);
      sleep();
      acquire(&log.lock);
    } else {
      log.outstanding += 1;
      release(&log.lock);
      break;
    }
  }
}

// 연산 하나가 끝났음을 알린다.
// 마지막으로 빠져나가는 연산이 전체 변경을 커밋한다.
void
end_op(void)
{
  int do_commit = 0;

  acquire(&log.lock);
  log.outstanding -= 1;
  if (log.committing)
    panic("log.committing");
  if (log.outstanding == 0) {
    do_commit = 1;
    log.committing = 1;
  } else {
    // 한 연산의 예약량이 줄었으므로 공간을 기다리던
    // begin_op()가 다시 검사하게 한다.
    wakeup(&log);
  }
  release(&log.lock);

  if (do_commit) {
    // 디스크 입출력은 잠들 수 있으므로 스핀락을 놓은 상태에서 커밋한다.
    // 그동안 committing 표시가 새 연산의 진입을 막는다.
    commit();
    acquire(&log.lock);
    log.committing = 0;
    log.ncommit += 1;
    wakeup(&log);
    release(&log.lock);
  }
}

// 캐시에 고정한 블록들의 최종 내용을 헤더 다음 위치부터 로그에 쓴다.
static void
write_log(void)
{
  int tail;

  for (tail = 0; tail < log.lh.n; tail++) {
    struct buf *to = bread(log.dev, log.start + tail + 1); // 로그 목적지
    struct buf *from = bread(log.dev, log.lh.block[tail]); // 수정한 원본
    memmove(to->data, from->data, BSIZE);
    bwrite(to); // 로그에 먼저 기록
    brelse(from);
    brelse(to);
  }
}

// 복구 코드가 중간 상태를 구분할 수 있도록 다음 네 단계의 순서를 지킨다.
static void
commit()
{
  if (log.lh.n > 0) {
    write_log();      // 1. 변경된 블록의 사본을 기록한다.
    write_head();     // 2. 헤더를 기록해 커밋을 확정한다.
    install_trans(0); // 3. 원래 디스크 위치에 반영한다.
    log.lh.n = 0;
    write_head(); // 4. 빈 헤더로 완료를 표시한다.
  }
}

// 호출 순서는 bread() → 데이터 수정 → log_write() → brelse()다.
// 여기서는 블록 번호만 등록하고 캐시에서 쫓겨나지 않도록 고정한다.
// 같은 트랜잭션에서 여러 번 고쳐도 커밋할 때 최종 내용만 한 번 기록한다.
void
log_write(struct buf *b)
{
  int i;

  acquire(&log.lock);
  if (log.lh.n >= LOGBLOCKS)
    panic("too big a transaction");
  if (log.outstanding < 1)
    panic("log_write outside of trans");

  for (i = 0; i < log.lh.n; i++) {
    if (log.lh.block[i] == b->blockno) // 같은 블록의 변경을 한 항목으로 합친다.
      break;
  }
  log.lh.block[i] = b->blockno;
  if (i == log.lh.n) { // 처음 등록하는 블록만 고정한다.
    bpin(b);
    log.lh.n++;
  }
  release(&log.lock);
}

// 진행 중인 연산이나 커밋이 있다면 다음 커밋이 끝날 때까지 기다린다.
// 깨어난 이유가 로그 공간 확보일 수도 있으므로 완료 횟수로 확인한다.
uint64
sys_sync(void)
{
  acquire(&log.lock);
  if (log.committing || log.outstanding > 0) {
    int n = log.ncommit + 1;
    while (log.ncommit < n) {
      sleep_prepare(&log);
      release(&log.lock);
      sleep();
      acquire(&log.lock);
    }
  }
  release(&log.lock);
  return 0;
}
