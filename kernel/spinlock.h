// 짧은 임계 구역을 한 번에 한 하트만 실행하도록 보호하는 스핀락이다.
struct spinlock {
  uint locked; // 0이면 비어 있고 1이면 누군가 보유 중이다.

  // 잠금 오용을 검사하고 문제를 추적하기 위한 정보
  char *name;      // 잠금 이름
  struct cpu *cpu; // 잠금을 보유한 하트
};
