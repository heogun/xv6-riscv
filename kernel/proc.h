// swtch.S가 커널 문맥 교환 때 저장하는 레지스터다.
// 필드 순서가 어셈블리의 오프셋을 결정한다.
struct context {
  uint64 ra;
  uint64 sp;

  // 호출받은 함수가 원래 값으로 복원해야 하는 레지스터
  uint64 s0;
  uint64 s1;
  uint64 s2;
  uint64 s3;
  uint64 s4;
  uint64 s5;
  uint64 s6;
  uint64 s7;
  uint64 s8;
  uint64 s9;
  uint64 s10;
  uint64 s11;
};

// 하트마다 독립된 스케줄러 문맥과 인터럽트 상태를 둔다.
struct cpu {
  struct proc *proc;      // 실행 중인 프로세스가 없으면 0
  struct context context; // 스케줄러로 돌아갈 때 복원할 문맥
  int noff;               // push_off()의 중첩 깊이
  int intena;             // 첫 push_off() 직전의 인터럽트 허용 상태
};

extern struct cpu cpus[NCPU];

// 사용자 모드와 커널 사이를 오갈 때 쓰는 프로세스별 트랩 프레임이다.
// 사용자 페이지 테이블에서 트램펄린 바로 아래 한 페이지를 차지한다.
// 커널에서는 p->trapframe으로 같은 물리 페이지에 접근한다.
// prepare_return()이 kernel_ 필드를 채우면 uservec가 다음 트랩 때 읽는다.
// 아래 숫자는 trampoline.S에서 사용하는 바이트 오프셋이다.
// 40부터는 사용자 레지스터다.
struct trapframe {
  /*   0 */ uint64 kernel_satp;   // 커널의 satp 값
  /*   8 */ uint64 kernel_sp;     // 커널 스택의 위쪽 경계
  /*  16 */ uint64 kernel_trap;   // usertrap() 주소
  /*  24 */ uint64 epc;           // 사용자 모드 복귀 주소
  /*  32 */ uint64 kernel_hartid; // 커널에서 쓰는 tp 값
  /*  40 */ uint64 ra;
  /*  48 */ uint64 sp;
  /*  56 */ uint64 gp;
  /*  64 */ uint64 tp;
  /*  72 */ uint64 t0;
  /*  80 */ uint64 t1;
  /*  88 */ uint64 t2;
  /*  96 */ uint64 s0;
  /* 104 */ uint64 s1;
  /* 112 */ uint64 a0;
  /* 120 */ uint64 a1;
  /* 128 */ uint64 a2;
  /* 136 */ uint64 a3;
  /* 144 */ uint64 a4;
  /* 152 */ uint64 a5;
  /* 160 */ uint64 a6;
  /* 168 */ uint64 a7;
  /* 176 */ uint64 s2;
  /* 184 */ uint64 s3;
  /* 192 */ uint64 s4;
  /* 200 */ uint64 s5;
  /* 208 */ uint64 s6;
  /* 216 */ uint64 s7;
  /* 224 */ uint64 s8;
  /* 232 */ uint64 s9;
  /* 240 */ uint64 s10;
  /* 248 */ uint64 s11;
  /* 256 */ uint64 t3;
  /* 264 */ uint64 t4;
  /* 272 */ uint64 t5;
  /* 280 */ uint64 t6;
};

enum procstate { UNUSED, USED, SLEEPING, RUNNABLE, RUNNING, ZOMBIE };

// 프로세스마다 유지하는 상태다. 필드별로 동시 접근을 막는 방법이 다르다.
struct proc {
  struct spinlock lock;

  // 아래 필드를 읽거나 변경할 때는 p->lock을 잡는다.
  enum procstate state; // 실행·대기·종료 상태
  void *chan;           // 등록한 대기 채널이 없으면 0
  int killed;           // 종료 요청을 받았으면 1
  int xstate;           // 부모의 wait에 전달할 종료 상태
  int pid;              // 프로세스 식별자

  // 부모 관계는 wait_lock으로 보호한다.
  // 두 잠금이 모두 필요하면 wait_lock을 먼저 잡는다.
  struct proc *parent; // 부모 프로세스

  // 현재 프로세스가 전용으로 쓰는 필드는 p->lock 없이 접근할 수 있다.
  uint64 kstack;               // 커널 스택의 낮은 쪽 가상 주소
  uint64 sz;                   // 사용자 메모리 크기(바이트)
  pagetable_t pagetable;       // 사용자 페이지 테이블
  struct trapframe *trapframe; // 트램펄린과 공유하는 저장 영역
  struct context context;      // 커널에서 실행을 재개할 문맥
  struct file *ofile[NOFILE];  // 파일 디스크립터별 열린 파일
  struct inode *cwd;           // 현재 작업 디렉터리
  char name[16];               // 디버깅용 프로세스 이름
};
