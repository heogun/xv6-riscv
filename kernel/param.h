#define NPROC       64                // 최대 프로세스 수
#define NCPU        8                 // 최대 하트 수
#define NOFILE      16                // 프로세스당 파일 디스크립터 수
#define NFILE       100               // 시스템 전체의 열린 파일 테이블 크기
#define NINODE      50                // 메모리에 보관할 아이노드 수
#define NDEV        10                // 장치 테이블 크기
#define ROOTDEV     1                 // 루트 파일 시스템의 장치 번호
#define MAXARG      32                // exec 인자 수의 상한
#define MAXOPBLOCKS 10                // 연산 하나에 예약할 로그 블록 수
#define LOGBLOCKS   (MAXOPBLOCKS * 3) // 로그에 기록할 데이터 블록 수
#define NBUF        (MAXOPBLOCKS * 3) // 버퍼 캐시에 담을 블록 수
#define FSSIZE      2000              // 파일 시스템 전체 블록 수
#define MAXPATH     128               // 끝의 널 문자를 포함한 경로 버퍼 크기
#define USERSTACK   1                 // 사용자 스택의 페이지 수
