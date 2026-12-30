// RISC-V 제어·상태 레지스터(CSR)와 Sv39 페이지 테이블의 비트 배치다.
// r_은 읽기, w_는 쓰기다. 어셈블리에서도 쓸 매크로는 조건부 영역 밖에 둔다.
#ifndef __ASSEMBLER__

// 현재 명령어를 실행하는 하드웨어 스레드(하트)의 식별자를 읽는다.
static inline uint64
r_mhartid()
{
  uint64 x;
  asm volatile("csrr %0, mhartid" : "=r"(x));
  return x;
}

// 머신 모드 상태 레지스터 mstatus

#define MSTATUS_MPP_MASK (3L << 11) // mret이 복원할 권한 수준
#define MSTATUS_MPP_M    (3L << 11)
#define MSTATUS_MPP_S    (1L << 11)
#define MSTATUS_MPP_U    (0L << 11)

static inline uint64
r_mstatus()
{
  uint64 x;
  asm volatile("csrr %0, mstatus" : "=r"(x));
  return x;
}

static inline void
w_mstatus(uint64 x)
{
  asm volatile("csrw mstatus, %0" : : "r"(x));
}

// mepc는 머신 모드에서 mret을 실행한 뒤 이어갈 명령어 주소다.
static inline void
w_mepc(uint64 x)
{
  asm volatile("csrw mepc, %0" : : "r"(x));
}

// 슈퍼바이저 모드 상태 레지스터 sstatus

#define SSTATUS_SPP  (1L << 8) // 이전 모드(1은 S, 0은 U)
#define SSTATUS_SPIE (1L << 5) // 트랩 직전의 S 모드 인터럽트 허용 상태
#define SSTATUS_UPIE (1L << 4) // 이전 U 모드 인터럽트 허용 상태
#define SSTATUS_SIE  (1L << 1) // S 모드 인터럽트 허용
#define SSTATUS_UIE  (1L << 0) // U 모드 인터럽트 허용

static inline uint64
r_sstatus()
{
  uint64 x;
  asm volatile("csrr %0, sstatus" : "=r"(x));
  return x;
}

static inline void
w_sstatus(uint64 x)
{
  asm volatile("csrw sstatus, %0" : : "r"(x));
}

// 지정한 비트만 켠다. 나머지 상태 비트는 보존한다.
static inline void
s_sstatus(uint64 x)
{
  __asm__ __volatile__("csrs sstatus, %0" ::"rK"(x) : "memory");
}

// 지정한 비트만 끈다.
static inline void
c_sstatus(uint64 x)
{
  __asm__ __volatile__("csrc sstatus, %0" ::"rK"(x) : "memory");
}

// 이전 값을 읽고 지정한 비트를 한 명령으로 끈다.
// push_off()가 이전 SIE를 기억할 때 쓴다.
static inline uint64
rc_sstatus(uint64 x)
{
  __asm__ __volatile__("csrrc %0, sstatus, %1" : "=r"(x) : "rK"(x) : "memory");
  return x;
}

// sip의 각 비트는 처리를 기다리는 인터럽트를 나타낸다.
static inline uint64
r_sip()
{
  uint64 x;
  asm volatile("csrr %0, sip" : "=r"(x));
  return x;
}

static inline void
w_sip(uint64 x)
{
  asm volatile("csrw sip, %0" : : "r"(x));
}

// sie는 sstatus의 전체 허용 비트와 별개로 인터럽트 종류별 수신을 제어한다.
#define SIE_SEIE (1L << 9) // 외부 장치
#define SIE_STIE (1L << 5) // 타이머
static inline uint64
r_sie()
{
  uint64 x;
  asm volatile("csrr %0, sie" : "=r"(x));
  return x;
}

static inline void
w_sie(uint64 x)
{
  asm volatile("csrw sie, %0" : : "r"(x));
}

// 머신 모드의 인터럽트 허용 레지스터
#define MIE_STIE (1L << 5) // S 모드 타이머
static inline uint64
r_mie()
{
  uint64 x;
  asm volatile("csrr %0, mie" : "=r"(x));
  return x;
}

static inline void
w_mie(uint64 x)
{
  asm volatile("csrw mie, %0" : : "r"(x));
}

// 트랩 진입 시 하드웨어가 sepc에 명령어 주소를 저장한다.
// sret은 복귀 시점의 sepc에서 실행을 이어 간다.
static inline void
w_sepc(uint64 x)
{
  asm volatile("csrw sepc, %0" : : "r"(x));
}

static inline uint64
r_sepc()
{
  uint64 x;
  asm volatile("csrr %0, sepc" : "=r"(x));
  return x;
}

// medeleg는 어떤 예외를 S 모드에 위임할지 정한다.
static inline uint64
r_medeleg()
{
  uint64 x;
  asm volatile("csrr %0, medeleg" : "=r"(x));
  return x;
}

static inline void
w_medeleg(uint64 x)
{
  asm volatile("csrw medeleg, %0" : : "r"(x));
}

// mideleg는 어떤 인터럽트를 S 모드에 위임할지 정한다.
static inline uint64
r_mideleg()
{
  uint64 x;
  asm volatile("csrr %0, mideleg" : "=r"(x));
  return x;
}

static inline void
w_mideleg(uint64 x)
{
  asm volatile("csrw mideleg, %0" : : "r"(x));
}

// stvec는 S 모드 트랩의 진입점을 가리킨다. 하위 두 비트는 벡터 방식을 정한다.
static inline void
w_stvec(uint64 x)
{
  asm volatile("csrw stvec, %0" : : "r"(x));
}

static inline uint64
r_stvec()
{
  uint64 x;
  asm volatile("csrr %0, stvec" : "=r"(x));
  return x;
}

// time이 stimecmp 이상이면 타이머 인터럽트가 대기 상태가 된다.
// 아래에서는 레지스터 이름 대신 같은 뜻의 CSR 번호 0x14d를 쓴다.
static inline uint64
r_stimecmp()
{
  uint64 x;
  // asm volatile("csrr %0, stimecmp" : "=r" (x) );
  asm volatile("csrr %0, 0x14d" : "=r"(x));
  return x;
}

static inline void
w_stimecmp(uint64 x)
{
  // asm volatile("csrw stimecmp, %0" : : "r" (x));
  asm volatile("csrw 0x14d, %0" : : "r"(x));
}

// 머신 모드 환경 설정 레지스터 menvcfg(0x30a)에서 S 모드 타이머 사용과
// 페이지 테이블의 접근·쓰기 비트 자동 갱신을 제어한다.

#define MENVCFG_STCE (1L << 63)
#define MENVCFG_ADUE (1L << 61)

static inline uint64
r_menvcfg()
{
  uint64 x;
  // asm volatile("csrr %0, menvcfg" : "=r" (x) );
  asm volatile("csrr %0, 0x30a" : "=r"(x));
  return x;
}

static inline void
w_menvcfg(uint64 x)
{
  // asm volatile("csrw menvcfg, %0" : : "r" (x));
  asm volatile("csrw 0x30a, %0" : : "r"(x));
}

// 물리 메모리 보호(PMP) 영역의 권한과 주소 경계를 설정한다.
static inline void
w_pmpcfg0(uint64 x)
{
  asm volatile("csrw pmpcfg0, %0" : : "r"(x));
}

static inline void
w_pmpaddr0(uint64 x)
{
  asm volatile("csrw pmpaddr0, %0" : : "r"(x));
}

// satp의 상위 모드 필드에 8을 넣으면 3단계 주소 변환 방식인 Sv39를 사용한다.
#define SATP_SV39 (8L << 60)

// 루트 페이지 테이블의 물리 주소를 4 KiB로 나눈 페이지 번호를 넣는다.
#define MAKE_SATP(pagetable) (SATP_SV39 | (((uint64)pagetable) >> 12))

// satp를 바꿀 때는 이전 주소 변환이 남지 않도록 sfence.vma도 실행한다.
static inline void
w_satp(uint64 x)
{
  asm volatile("csrw satp, %0" : : "r"(x));
}

static inline uint64
r_satp()
{
  uint64 x;
  asm volatile("csrr %0, satp" : "=r"(x));
  return x;
}

// scause의 최상위 비트는 인터럽트 여부를, 나머지 비트는 원인 번호를 나타낸다.
static inline uint64
r_scause()
{
  uint64 x;
  asm volatile("csrr %0, scause" : "=r"(x));
  return x;
}

// stval은 트랩의 부가 정보를 담는다. 페이지 폴트라면 문제가 된 가상 주소다.
static inline uint64
r_stval()
{
  uint64 x;
  asm volatile("csrr %0, stval" : "=r"(x));
  return x;
}

// mcounteren으로 낮은 권한 수준에서 읽을 수 있는 카운터를 지정한다.
static inline void
w_mcounteren(uint64 x)
{
  asm volatile("csrw mcounteren, %0" : : "r"(x));
}

static inline uint64
r_mcounteren()
{
  uint64 x;
  asm volatile("csrr %0, mcounteren" : "=r"(x));
  return x;
}

// 타이머 인터럽트의 다음 시점을 계산할 때 쓰는 시간 카운터다.
static inline uint64
r_time()
{
  uint64 x;
  asm volatile("csrr %0, time" : "=r"(x));
  return x;
}

// 현재 하트에서 S 모드 인터럽트를 허용한다.
static inline void
intr_on()
{
  s_sstatus(SSTATUS_SIE);
}

// 현재 하트에서 S 모드 인터럽트를 막는다.
static inline void
intr_off()
{
  c_sstatus(SSTATUS_SIE);
}

// 현재 하트의 SIE 비트가 켜져 있는지 확인한다.
static inline int
intr_get()
{
  uint64 x = r_sstatus();
  return (x & SSTATUS_SIE) != 0;
}

// 현재 스택 포인터를 읽는다.
static inline uint64
r_sp()
{
  uint64 x;
  asm volatile("mv %0, sp" : "=r"(x));
  return x;
}

// 커널은 스레드 포인터 tp에 cpus[]의 인덱스인 하트 식별자를 보관한다.
// 사용자 모드의 tp는 트랩 프레임에 따로 저장한다.
static inline uint64
r_tp()
{
  uint64 x;
  asm volatile("mv %0, tp" : "=r"(x));
  return x;
}

static inline void
w_tp(uint64 x)
{
  asm volatile("mv tp, %0" : : "r"(x));
}

// 호출한 쪽으로 돌아갈 주소가 담긴 ra를 읽는다.
static inline uint64
r_ra()
{
  uint64 x;
  asm volatile("mv %0, ra" : "=r"(x));
  return x;
}

// 현재 하트에서 페이지 테이블 변경을 이후 주소 변환에 반영한다.
static inline void
sfence_vma()
{
  // 두 피연산자가 모두 zero이면 이 하트의 주소 변환 캐시(TLB) 전체를 비운다.
  asm volatile("sfence.vma zero, zero" ::: "memory");
}

// 장치 레지스터 접근과 일반 메모리 접근이 이 경계를 넘어 재정렬되지 않게 한다.
static inline void
io_fence()
{
  asm volatile("fence iorw, iorw" ::: "memory");
}

// 이 하트가 이후 명령어를 가져올 때 앞서 메모리에 쓴 코드를 볼 수 있게 한다.
static inline void
icache_fence()
{
  asm volatile("fence.i" ::: "memory");
}

typedef uint64 pte_t;
typedef uint64 *pagetable_t; // 한 페이지에 8바이트 항목 512개

#endif // __ASSEMBLER__

#define PGSIZE  4096 // 한 페이지의 바이트 수
#define PGSHIFT 12   // 페이지 안의 오프셋 비트 수

// 페이지 경계에 맞춰 크기를 올림하거나 주소를 해당 페이지 시작 위치로 내린다.
#define PGROUNDUP(sz)  (((sz) + PGSIZE - 1) & ~(PGSIZE - 1))
#define PGROUNDDOWN(a) (((a)) & ~(PGSIZE - 1))

// V는 유효 여부, R·W·X는 각각 읽기·쓰기·실행 권한이다.
#define PTE_V (1L << 0) // 유효한 항목
#define PTE_R (1L << 1)
#define PTE_W (1L << 2)
#define PTE_X (1L << 3)
#define PTE_U (1L << 4) // 사용자 모드 접근 허용

// 물리 주소의 하위 12비트를 버리고 페이지 번호를 PTE의 10번 비트부터 넣는다.
// 반대로 PTE2PA는 하위 10비트의 플래그를 떼고 페이지 시작 주소를 복원한다.
#define PA2PTE(pa) ((((uint64)pa) >> 12) << 10)

#define PTE2PA(pte) (((pte) >> 10) << 12)

#define PTE_FLAGS(pte) ((pte) & 0x3FF)

// 가상 주소에서 각 단계의 인덱스 9비트를 꺼낸다.
// walk()는 2 → 1 → 0 순서로 내려간다.
#define PXMASK         0x1FF // 한 단계의 9비트 마스크
#define PXSHIFT(level) (PGSHIFT + (9 * (level)))
#define PX(level, va)  ((((uint64)(va)) >> PXSHIFT(level)) & PXMASK)

// MAXVA는 xv6가 사용하는 가상 주소 범위의 끝으로, 그 자체는 포함하지 않는다.
// Sv39의 38번 비트가 1이면 상위 비트까지 부호를 확장해야 하므로
// xv6는 이 비트가 0인 아래쪽 절반만 쓴다.
#define MAXVA (1L << (9 + 9 + 9 + 12 - 1))
