// 디스크 블록 하나의 메모리 사본이다.
// refcnt가 0일 때만 다른 블록에 재사용할 수 있다.
struct buf {
  int valid; // data가 이 블록의 내용을 담고 있는가
  int disk;  // 디스크 요청이 아직 진행 중인가
  uint dev;
  uint blockno;
  struct sleeplock lock;
  uint refcnt;
  struct buf *prev; // 최근 사용 순서로 연결하는 이중 연결 리스트
  struct buf *next;
  uchar data[BSIZE];
};
