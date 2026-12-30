// VirtIO 장치의 메모리 매핑 레지스터와 요청 큐 형식이다.
// xv6는 QEMU에서 이 구성을 사용한다.
// VirtIO 1.1 명세
// https://docs.oasis-open.org/virtio/virtio/v1.1/virtio-v1.1.pdf

// QEMU의 virtio_mmio.h에 정의된 오프셋이다. 기준 주소는 0x10001000이다.
// clang-format off
#define VIRTIO_MMIO_MAGIC_VALUE		0x000 // 0x74726976
#define VIRTIO_MMIO_VERSION		0x004 // 인터페이스 버전은 2여야 한다.
#define VIRTIO_MMIO_DEVICE_ID		0x008 // 1은 네트워크, 2는 디스크
#define VIRTIO_MMIO_VENDOR_ID		0x00c // 0x554d4551
#define VIRTIO_MMIO_DEVICE_FEATURES	0x010
#define VIRTIO_MMIO_DRIVER_FEATURES	0x020
#define VIRTIO_MMIO_QUEUE_SEL		0x030 // 설정할 큐 선택(쓰기 전용)
#define VIRTIO_MMIO_QUEUE_NUM_MAX	0x034 // 큐 최대 크기(읽기 전용)
#define VIRTIO_MMIO_QUEUE_NUM		0x038 // 사용할 큐 크기(쓰기 전용)
#define VIRTIO_MMIO_QUEUE_READY		0x044 // 큐 준비 상태
#define VIRTIO_MMIO_QUEUE_NOTIFY	0x050 // 요청 제출 알림(쓰기 전용)
#define VIRTIO_MMIO_INTERRUPT_STATUS	0x060 // 인터럽트 상태(읽기 전용)
#define VIRTIO_MMIO_INTERRUPT_ACK	0x064 // 인터럽트 수신 확인(쓰기 전용)
#define VIRTIO_MMIO_STATUS		0x070 // 장치 초기화 상태(읽기·쓰기)
#define VIRTIO_MMIO_QUEUE_DESC_LOW	0x080 // 서술자 테이블의 물리 주소
#define VIRTIO_MMIO_QUEUE_DESC_HIGH	0x084
#define VIRTIO_MMIO_DRIVER_DESC_LOW	0x090 // 요청 링의 물리 주소
#define VIRTIO_MMIO_DRIVER_DESC_HIGH	0x094
#define VIRTIO_MMIO_DEVICE_DESC_LOW	0x0a0 // 완료 링의 물리 주소
#define VIRTIO_MMIO_DEVICE_DESC_HIGH	0x0a4
// clang-format on

// 장치 초기화 단계마다 설정하는 상태 비트(QEMU virtio_config.h)
#define VIRTIO_CONFIG_S_ACKNOWLEDGE 1
#define VIRTIO_CONFIG_S_DRIVER      2
#define VIRTIO_CONFIG_S_DRIVER_OK   4
#define VIRTIO_CONFIG_S_FEATURES_OK 8

// 기능 협상에 쓰는 비트 번호다.
// 실제 마스크는 1을 이만큼 왼쪽으로 이동해 만든다.
#define VIRTIO_BLK_F_RO             5  /* 읽기 전용 디스크 */
#define VIRTIO_BLK_F_SCSI           7  /* SCSI 명령 전달 */
#define VIRTIO_BLK_F_FLUSH          9  /* 캐시 비우기 명령 */
#define VIRTIO_BLK_F_CONFIG_WCE     11 /* 쓰기 캐시 모드 설정 */
#define VIRTIO_BLK_F_MQ             12 /* 여러 요청 큐 지원 */
#define VIRTIO_F_ANY_LAYOUT         27
#define VIRTIO_RING_F_INDIRECT_DESC 28
#define VIRTIO_RING_F_EVENT_IDX     29

// 큐의 서술자 개수는 2의 거듭제곱이어야 한다.
#define NUM 8

// 서술자 하나가 메모리 구간의 주소, 길이, 접근 방향, 다음 서술자 번호를 담는다.
struct virtq_desc {
  uint64 addr;
  uint32 len;
  uint16 flags;
  uint16 next;
};
#define VRING_DESC_F_NEXT  1 // 체인에 다음 서술자가 있음
#define VRING_DESC_F_WRITE 2 // 장치가 메모리에 씀

// 요청 링(avail)은 드라이버가 채우고 장치가 읽는다.
struct virtq_avail {
  uint16 flags;     // 항상 0
  uint16 idx;       // 드라이버가 다음에 채울 위치를 계산하는 카운터
  uint16 ring[NUM]; // 각 요청의 첫 서술자 번호
  uint16 unused;
};

// 장치가 완료 링(used)에 기록하는 항목 하나다.
// 드라이버는 id로 원래 요청을 찾는다.
struct virtq_used_elem {
  uint32 id; // 처리를 마친 체인의 첫 서술자 번호
  uint32 len;
};

struct virtq_used {
  uint16 flags; // 항상 0
  uint16 idx;   // 장치가 완료 항목을 추가할 때 증가시킨다.
  struct virtq_used_elem ring[NUM];
};

// VirtIO 명세 5.2절의 블록 장치 전용 요청 형식이다.

#define VIRTIO_BLK_T_IN  0 // 디스크에서 메모리로 읽기
#define VIRTIO_BLK_T_OUT 1 // 메모리에서 디스크로 쓰기

// 요청의 첫 서술자가 가리키는 헤더다. 다음 두 서술자는 각각
// 데이터 블록과 장치가 결과를 쓸 한 바이트를 가리킨다.
struct virtio_blk_req {
  uint32 type; // 읽기(IN) 또는 쓰기(OUT)
  uint32 reserved;
  uint64 sector;
};
