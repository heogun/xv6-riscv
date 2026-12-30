// 커널과 사용자 프로그램이 함께 쓰는 부호 없는 정수형이다.
typedef unsigned int uint;
typedef unsigned short ushort;
typedef unsigned char uchar;

// 숫자는 비트 수를 나타낸다. xv6의 RV64 환경에서 long은 64비트다.
typedef unsigned char uint8;
typedef unsigned short uint16;
typedef unsigned int uint32;
typedef unsigned long uint64;

// 페이지 디렉터리 항목 하나가 차지하는 크기는 64비트다.
typedef uint64 pde_t;
