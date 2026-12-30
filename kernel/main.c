#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "defs.h"

// 0번 하트가 공용 자료 구조를 준비한 뒤 다른 하트에 알리는 표시다.
volatile static int started = 0;

// 모든 하트가 start()에서 이곳으로 온다. 공용 초기화는 한 번만 수행한다.
void
main()
{
  if (cpuid() == 0) {
    consoleinit();
    printkinit();
    printk("\n");
    printk("xv6 kernel is booting\n");
    printk("\n");
    kinit();            // 물리 페이지 할당기
    kvminit();          // 커널 페이지 테이블과 프로세스별 커널 스택 매핑
    kvminithart();      // 이 하트의 주소 변환 시작
    procinit();         // 프로세스 테이블의 잠금과 초기 상태
    trapinit();         // 틱 카운터 잠금
    trapinithart();     // 커널 트랩 진입점 등록
    plicinit();         // 장치 인터럽트 우선순위
    plicinithart();     // 이 하트의 장치 인터럽트 수신 설정
    binit();            // 버퍼 캐시
    iinit();            // 아이노드 테이블
    fileinit();         // 열린 파일 테이블
    virtio_disk_init(); // 가상 디스크
    userinit();         // 첫 사용자 프로세스를 실행 가능 상태로 전환

    // release와 아래의 acquire가 짝을 이뤄 초기화 결과를 다른 하트에 공개한다.
    __atomic_store_n(&started, 1, __ATOMIC_RELEASE);
  } else {
    while (__atomic_load_n(&started, __ATOMIC_ACQUIRE) == 0)
      ;

    printk("hart %d starting\n", cpuid());
    kvminithart();  // 공용 페이지 테이블을 이 하트에도 적용
    trapinithart(); // 하트별 트랩 진입점 등록
    plicinithart(); // 하트별 인터럽트 수신 설정
  }

  // 이제 각 하트가 독립적으로 실행할 프로세스를 고른다.
  scheduler();
}
