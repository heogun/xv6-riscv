// QEMU virt 머신의 물리 주소와 xv6의 가상 주소 배치

// QEMU의 hw/riscv/virt.c에서 정한 주요 물리 주소다.
//   0x00001000  부팅 ROM
//   0x02000000  하트별 인터럽트 제어기(CLINT)
//   0x0c000000  플랫폼 인터럽트 제어기(PLIC)
//   0x10000000  직렬 포트(UART)
//   0x10001000  VirtIO 디스크
//   0x80000000  RAM 시작 지점이자 커널 진입점

// RAM의 낮은 주소부터 커널 코드와 데이터가 놓인다. 링커가 표시한 end 이후의
// 완전한 페이지부터 PHYSTOP 직전까지를 물리 페이지 할당기가 관리한다.

// 메모리에 매핑된 직렬 포트 레지스터와 인터럽트 번호
#define UART0     0x10000000L
#define UART0_IRQ 10

// VirtIO 장치의 메모리 매핑 입출력(MMIO) 주소와 인터럽트 번호
#define VIRTIO0     0x10001000
#define VIRTIO0_IRQ 1

// 하트마다 4바이트씩 배정된 CLINT 레지스터
#define CLINT_BASE  0x02000000L
#define CLINT(hart) (CLINT_BASE + (hart) * 4)

// PLIC의 우선순위와 대기 상태는 공용이고, 수신 설정과 처리는 하트별이다.
#define PLIC                 0x0c000000L
#define PLIC_PRIORITY        (PLIC + 0x0)
#define PLIC_PENDING         (PLIC + 0x1000)
#define PLIC_SENABLE(hart)   (PLIC + 0x2080 + (hart) * 0x100)
#define PLIC_SPRIORITY(hart) (PLIC + 0x201000 + (hart) * 0x2000)
#define PLIC_SCLAIM(hart)    (PLIC + 0x201004 + (hart) * 0x2000)

// 커널과 사용자 페이지가 공유하는 물리 메모리 범위는 [KERNBASE, PHYSTOP)이다.
#define KERNBASE 0x80000000L
#define PHYSTOP  (KERNBASE + 128 * 1024 * 1024)

// 페이지 테이블을 바꾸는 동안에도 실행이 이어지도록 두 주소 공간의
// 맨 위 페이지에 같은 트램펄린 코드를 매핑한다.
#define TRAMPOLINE (MAXVA - PGSIZE)

// 트램펄린 아래에 커널 스택을 배치한다. 스택 사이의 한 페이지는
// 매핑하지 않아 스택이 넘치면 페이지 폴트가 발생한다.
#define KSTACK(p) (TRAMPOLINE - ((p) + 1) * 2 * PGSIZE)

// 사용자 페이지 테이블에서 낮은 주소부터 높은 주소까지의 배치
//   코드 → 데이터와 BSS → 보호 페이지 → 고정 크기 스택 → 확장 가능한 힙
//   ...
//   TRAPFRAME   현재 프로세스의 레지스터를 저장하는 페이지
//   TRAMPOLINE  커널과 공유하는 트랩 진입·복귀 코드
// 위 두 페이지는 사용자 페이지 테이블에 있어도 사용자 모드에서 접근할 수 없다.
#define TRAPFRAME (TRAMPOLINE - PGSIZE)
