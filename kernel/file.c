// 프로세스별 파일 디스크립터가 가리키는 열린 파일을 시스템 전체에서 관리한다.
// 여러 디스크립터가 같은 file을 가리키면 참조 수와 파일 오프셋을 공유한다.

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "fs.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "file.h"
#include "stat.h"
#include "proc.h"

struct devsw devsw[NDEV];
struct {
  struct spinlock lock;
  struct file file[NFILE];
} ftable;

// 열린 파일 테이블에서 빈 칸을 찾고 참조 수를 바꾸는 작업을 보호한다.
void
fileinit(void)
{
  initlock(&ftable.lock, "ftable");
}

// 참조가 없는 첫 칸을 예약한다. 종류와 접근 권한은 호출자가 채운다.
struct file *
filealloc(void)
{
  struct file *f;

  acquire(&ftable.lock);
  for (f = ftable.file; f < ftable.file + NFILE; f++) {
    if (f->ref == 0) {
      f->ref = 1;
      release(&ftable.lock);
      return f;
    }
  }
  release(&ftable.lock);
  return 0;
}

// dup 또는 fork로 같은 열린 파일을 가리키는 참조 하나를 추가한다.
struct file *
filedup(struct file *f)
{
  acquire(&ftable.lock);
  if (f->ref < 1)
    panic("filedup");
  f->ref++;
  release(&ftable.lock);
  return f;
}

// 참조를 하나 놓고 마지막 참조가 사라진 경우에만 실제 자원을 닫는다.
void
fileclose(struct file *f)
{
  struct file ff;

  acquire(&ftable.lock);
  if (f->ref < 1)
    panic("fileclose");
  if (--f->ref > 0) {
    release(&ftable.lock);
    return;
  }
  // 잠금을 풀면 이 칸이 재사용될 수 있다.
  // 잠들 수 있는 정리 작업은 사본으로 진행한다.
  ff = *f;
  f->ref = 0;
  f->type = FD_NONE;
  release(&ftable.lock);

  if (ff.type == FD_PIPE) {
    pipeclose(ff.pipe, ff.writable);
  } else if (ff.type == FD_INODE || ff.type == FD_DEVICE) {
    begin_op();
    iput(ff.ip);
    end_op();
  }
}

// 아이노드의 속성을 커널에 먼저 모은 뒤
// 사용자 주소 addr의 stat 구조체로 복사한다.
int
filestat(struct file *f, uint64 addr)
{
  struct proc *p = myproc();
  struct stat st;

  if (f->type == FD_INODE || f->type == FD_DEVICE) {
    // 구조체의 패딩까지 사용자에게 복사되므로 바이트 전체를 먼저 지운다.
    memset(&st, 0, sizeof(st));
    ilock(f->ip);
    stati(f->ip, &st);
    iunlock(f->ip);
    if (copyout(p->pagetable, p->sz, addr, (char *)&st, sizeof(st)) < 0)
      return -1;
    return 0;
  }
  return -1;
}

// 파일 종류에 맞는 읽기 함수를 골라 사용자 버퍼 addr에 최대 n바이트를 전달한다.
int
fileread(struct file *f, uint64 addr, int n)
{
  int r = 0;

  if (f->readable == 0 || n < 0)
    return -1;

  if (f->type == FD_PIPE) {
    r = piperead(f->pipe, addr, n);
  } else if (f->type == FD_DEVICE) {
    if (f->major < 0 || f->major >= NDEV || !devsw[f->major].read)
      return -1;
    r = devsw[f->major].read(1, addr, n);
  } else if (f->type == FD_INODE) {
    // 같은 file을 공유하는 읽기끼리 겹치지 않도록
    // 데이터 접근과 오프셋 갱신을 함께 잠근다.
    ilock(f->ip);
    if ((r = readi(f->ip, 1, addr, f->off, n)) > 0)
      f->off += r;
    iunlock(f->ip);
  } else {
    panic("fileread");
  }

  return r;
}

// 사용자 주소 addr에서 n바이트를 가져와 파이프, 장치 또는 아이노드에 쓴다.
int
filewrite(struct file *f, uint64 addr, int n)
{
  int r, ret = 0;

  if (f->writable == 0 || n < 0)
    return -1;

  if (f->type == FD_PIPE) {
    ret = pipewrite(f->pipe, addr, n);
  } else if (f->type == FD_DEVICE) {
    if (f->major < 0 || f->major >= NDEV || !devsw[f->major].write)
      return -1;
    ret = devsw[f->major].write(1, addr, n);
  } else if (f->type == FD_INODE) {
    // 한 번의 쓰기가 로그 예약량을 넘지 않도록 나눈다. 아이노드와 간접 블록에
    // 각각 한 블록, 경계에 걸친 쓰기에 두 블록의 여유를 둔다.
    // 남은 공간은 데이터와 할당 비트맵 갱신에 쓸 수 있도록 둘로 나눈다.
    int max = ((MAXOPBLOCKS - 1 - 1 - 2) / 2) * BSIZE;
    int i = 0;
    while (i < n) {
      int n1 = n - i;
      if (n1 > max)
        n1 = max;

      begin_op();
      ilock(f->ip);
      if ((r = writei(f->ip, 1, addr + i, f->off, n1)) > 0)
        f->off += r;
      iunlock(f->ip);
      end_op();

      if (r != n1) {
        // 요청한 양을 모두 쓰지 못했으므로 다음 조각은 처리하지 않는다.
        break;
      }
      i += r;
    }
    ret = (i == n ? n : -1);
  } else {
    panic("filewrite");
  }

  return ret;
}
