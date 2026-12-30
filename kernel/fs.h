// 커널과 사용자 프로그램, mkfs가 공유하는 디스크상의 파일 시스템 형식이다.

#define ROOTINO 1    // 루트 디렉터리의 아이노드 번호
#define BSIZE   1024 // 파일 시스템 블록 크기(바이트)

// 디스크는 낮은 블록 번호부터 다음 순서로 배치한다.
// 부트 블록 → 슈퍼블록 → 로그 → 아이노드 → 할당 비트맵 → 데이터 블록
// mkfs가 크기와 시작 위치를 계산해 슈퍼블록에 기록하고 커널이 부팅 때 읽는다.
struct superblock {
  uint magic;      // 파일 시스템 식별자 FSMAGIC
  uint size;       // 이미지 전체 블록 수
  uint nblocks;    // 데이터 블록 수
  uint ninodes;    // 아이노드 수
  uint nlog;       // 헤더를 포함한 로그 블록 수
  uint logstart;   // 로그의 첫 블록 번호
  uint inodestart; // 아이노드 영역의 첫 블록 번호
  uint bmapstart;  // 할당 비트맵의 첫 블록 번호
};

#define FSMAGIC 0x10203040

#define NDIRECT   12
#define NINDIRECT (BSIZE / sizeof(uint))
#define MAXFILE   (NDIRECT + NINDIRECT)
#define NLINK_MAX 32767 // 부호 있는 short로 표현할 수 있는 최대 링크 수

// 디스크에 저장하는 아이노드다.
// 메모리에서만 필요한 잠금과 참조 수는 file.h에 있다.
struct dinode {
  short type;              // 파일 종류(0은 미할당)
  short major;             // 장치 종류 번호
  short minor;             // 같은 종류 안에서의 장치 번호
  short nlink;             // 이 아이노드를 가리키는 링크 수
  uint size;               // 파일 크기(바이트)
  uint addrs[NDIRECT + 1]; // 직접 블록 번호들과 마지막 간접 블록 번호
};

// 한 블록에 들어가는 아이노드 수
#define IPB (BSIZE / sizeof(struct dinode))

// i번 아이노드가 들어 있는 블록 번호
#define IBLOCK(i, sb) ((i) / IPB + sb.inodestart)

// 비트맵 한 블록이 나타낼 수 있는 디스크 블록 수
#define BPB (BSIZE * 8)

// b번 블록의 할당 여부를 기록한 비트맵 블록 번호
#define BBLOCK(b, sb) ((b) / BPB + sb.bmapstart)

// 디렉터리는 이름과 아이노드 번호를 짝지은 dirent가 연달아 들어 있는 파일이다.
#define DIRSIZ 14

// 이름이 DIRSIZ바이트를 모두 쓰면 끝에 널 문자가 없으므로
// 비교할 길이를 제한해야 한다.
struct dirent {
  ushort inum;
  char name[DIRSIZ] __attribute__((nonstring));
};
