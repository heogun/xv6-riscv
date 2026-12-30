// fstat가 사용자 프로그램에 돌려주는 파일 종류와 속성이다.
#define T_DIR    1 // 디렉터리
#define T_FILE   2 // 일반 파일
#define T_DEVICE 3 // 장치

struct stat {
  int dev;     // 파일 시스템이 있는 장치
  uint ino;    // 아이노드 번호
  short type;  // 파일 종류
  short nlink; // 하드 링크 수
  uint64 size; // 파일 크기(바이트)
};
