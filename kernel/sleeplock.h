// 디스크 입출력처럼 오래 걸리는 작업 동안 프로세스가 보유할 수 있는 슬립락이다.
struct sleeplock {
  uint locked;        // 슬립락 보유 여부
  struct spinlock lk; // 슬립락의 내부 상태를 보호하는 스핀락

  // 잠금 소유자를 확인하기 위한 정보
  char *name; // 잠금 이름
  int pid;    // 보유한 프로세스의 PID
};
