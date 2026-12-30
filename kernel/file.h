// 프로세스의 ofile[fd]가 가리키는 열린 파일이다.
// 종류에 따라 사용하는 필드가 다르다.
struct file {
  enum { FD_NONE, FD_PIPE, FD_INODE, FD_DEVICE } type;
  int ref; // 이 열린 파일을 가리키는 참조 수
  char readable;
  char writable;
  struct pipe *pipe; // 파이프 양쪽 끝에서 공유하는 버퍼
  struct inode *ip;  // 일반 파일과 장치의 아이노드
  uint off;          // 다음에 읽거나 쓸 바이트 위치
  short major;       // 장치 연산을 찾을 테이블 인덱스
};

#define major(dev)  ((dev) >> 16 & 0xFFFF)
#define minor(dev)  ((dev) & 0xFFFF)
#define mkdev(m, n) ((uint)((m) << 16 | (n)))

// 디스크의 dinode에 참조 관리 정보와 잠금을 더한 메모리상의 아이노드다.
struct inode {
  uint dev;              // 디스크 장치 번호
  uint inum;             // 장치 안의 아이노드 번호
  int ref;               // 메모리 참조 수
  struct sleeplock lock; // 아래 필드와 파일 내용을 보호한다.
  int valid;             // 디스크의 속성을 읽어 왔는가

  short type; // 여기부터 디스크에 저장하는 필드다.
  short major;
  short minor;
  short nlink;
  uint size;
  uint addrs[NDIRECT + 1];
};

// 장치의 major 번호로 해당 드라이버의 읽기·쓰기 함수를 찾는다.
struct devsw {
  int (*read)(int, uint64, int);
  int (*write)(int, uint64, int);
};

extern struct devsw devsw[];

#define CONSOLE 1
