// QEMU의 VirtIO 블록 장치를 메모리 매핑 입출력으로 제어한다.
// 드라이버가 요청 링에 작업을 올리면 장치가 완료 링과 인터럽트로 결과를 알린다.
// Makefile에서 다음 옵션으로 fs.img를 장치에 연결한다.
// qemu ... -drive file=fs.img,if=none,format=raw,id=x0 -device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0
//

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "buf.h"
#include "virtio.h"

// 레지스터 오프셋 r을 메모리에 매핑된 주소로 바꾼다.
#define R(r) ((volatile uint32 *)(VIRTIO0 + (r)))

static struct disk {
  // 직접 메모리 접근(DMA)에 쓸 서술자 NUM개를 모아 둔 테이블이다.
  // 한 요청에 필요한 메모리 구간들은 next 필드로 연결한다.
  // 서술자가 연속일 필요는 없다.
  struct virtq_desc *desc;

  // 요청 링은 드라이버가 채운다.
  // 각 칸에는 장치가 따라갈 체인의 첫 번호만 넣는다.
  struct virtq_avail *avail;

  // 완료 링은 장치가 채운다. 완료된 요청도 체인의 첫 번호로 식별한다.
  struct virtq_used *used;

  // 여기부터는 장치와 공유하는 큐를 관리하기 위해
  // 드라이버가 따로 유지하는 상태다.
  char free[NUM];  // 비어 있는 서술자는 1
  uint16 used_idx; // 다음에 확인할 완료 항목의 순번

  // 완료 인터럽트가 오면 첫 서술자 번호로 대기 중인
  // 버퍼와 결과 바이트를 찾는다.
  struct {
    struct buf *b;
    char status;
  } info[NUM];

  // 체인의 첫 번호로 바로 찾을 수 있게 서술자 수만큼 요청 헤더를 준비한다.
  struct virtio_blk_req ops[NUM];

  struct spinlock vdisk_lock;

} disk;

// 장치가 예상한 VirtIO 디스크인지 확인하고 기능 협상과 큐 등록을 마친다.
void
virtio_disk_init(void)
{
  uint32 status = 0;

  initlock(&disk.vdisk_lock, "virtio_disk");

  if (*R(VIRTIO_MMIO_MAGIC_VALUE) != 0x74726976 ||
      *R(VIRTIO_MMIO_VERSION) != 2 || *R(VIRTIO_MMIO_DEVICE_ID) != 2 ||
      *R(VIRTIO_MMIO_VENDOR_ID) != 0x554d4551) {
    panic("could not find virtio disk");
  }

  // 이전 설정을 지워 초기 상태로 되돌린다.
  *R(VIRTIO_MMIO_STATUS) = status;

  // 장치를 발견했음을 알린다.
  status |= VIRTIO_CONFIG_S_ACKNOWLEDGE;
  *R(VIRTIO_MMIO_STATUS) = status;

  // 이 드라이버로 장치를 제어하겠다고 알린다.
  status |= VIRTIO_CONFIG_S_DRIVER;
  *R(VIRTIO_MMIO_STATUS) = status;

  // 장치가 제안한 기능 중 이 드라이버에서 사용하지 않는 비트를 지운다.
  uint64 features = *R(VIRTIO_MMIO_DEVICE_FEATURES);
  features &= ~(1 << VIRTIO_BLK_F_RO);
  features &= ~(1 << VIRTIO_BLK_F_SCSI);
  features &= ~(1 << VIRTIO_BLK_F_FLUSH);
  features &= ~(1 << VIRTIO_BLK_F_CONFIG_WCE);
  features &= ~(1 << VIRTIO_BLK_F_MQ);
  features &= ~(1 << VIRTIO_F_ANY_LAYOUT);
  features &= ~(1 << VIRTIO_RING_F_EVENT_IDX);
  features &= ~(1 << VIRTIO_RING_F_INDIRECT_DESC);
  *R(VIRTIO_MMIO_DRIVER_FEATURES) = features;

  // 선택한 기능 조합을 장치에 제출한다.
  status |= VIRTIO_CONFIG_S_FEATURES_OK;
  *R(VIRTIO_MMIO_STATUS) = status;

  // 장치가 조합을 받아들였다면 FEATURES_OK가 여전히 설정돼 있다.
  status = *R(VIRTIO_MMIO_STATUS);
  if (!(status & VIRTIO_CONFIG_S_FEATURES_OK))
    panic("virtio disk FEATURES_OK unset");

  // xv6는 0번 요청 큐 하나만 사용한다.
  *R(VIRTIO_MMIO_QUEUE_SEL) = 0;

  // 이미 동작하는 큐의 주소를 덮어쓰면 안 된다.
  if (*R(VIRTIO_MMIO_QUEUE_READY))
    panic("virtio disk should not be ready");

  // 장치가 제공하는 큐에 NUM개의 서술자가 들어가는지 확인한다.
  uint32 max = *R(VIRTIO_MMIO_QUEUE_NUM_MAX);
  if (max == 0)
    panic("virtio disk has no queue 0");
  if (max < NUM)
    panic("virtio disk max queue too short");

  // 서술자 테이블과 두 링에 각각 한 페이지를 할당하고 0으로 초기화한다.
  disk.desc = kalloc();
  disk.avail = kalloc();
  disk.used = kalloc();
  if (!disk.desc || !disk.avail || !disk.used)
    panic("virtio disk kalloc");
  memset(disk.desc, 0, PGSIZE);
  memset(disk.avail, 0, PGSIZE);
  memset(disk.used, 0, PGSIZE);

  // 실제 사용할 서술자 수를 알린다.
  *R(VIRTIO_MMIO_QUEUE_NUM) = NUM;

  // 장치가 접근할 64비트 물리 주소를 하위·상위 32비트로 나누어 등록한다.
  *R(VIRTIO_MMIO_QUEUE_DESC_LOW) = (uint64)disk.desc;
  *R(VIRTIO_MMIO_QUEUE_DESC_HIGH) = (uint64)disk.desc >> 32;
  *R(VIRTIO_MMIO_DRIVER_DESC_LOW) = (uint64)disk.avail;
  *R(VIRTIO_MMIO_DRIVER_DESC_HIGH) = (uint64)disk.avail >> 32;
  *R(VIRTIO_MMIO_DEVICE_DESC_LOW) = (uint64)disk.used;
  *R(VIRTIO_MMIO_DEVICE_DESC_HIGH) = (uint64)disk.used >> 32;

  // 장치가 이 큐에 접근할 수 있게 한다.
  *R(VIRTIO_MMIO_QUEUE_READY) = 0x1;

  // 처음에는 모든 서술자가 비어 있다.
  for (int i = 0; i < NUM; i++)
    disk.free[i] = 1;

  // 드라이버가 요청을 제출할 준비를 마쳤음을 알린다.
  status |= VIRTIO_CONFIG_S_DRIVER_OK;
  *R(VIRTIO_MMIO_STATUS) = status;

  // VIRTIO0_IRQ의 전달과 분기는 plic.c와 trap.c가 맡는다.
}

// 빈 서술자 하나를 예약하고 번호를 반환한다.
// 남은 서술자가 없으면 -1을 반환한다.
static int
alloc_desc()
{
  for (int i = 0; i < NUM; i++) {
    if (disk.free[i]) {
      disk.free[i] = 0;
      return i;
    }
  }
  return -1;
}

// 서술자를 비우고 여유 공간을 기다리는 프로세스를 깨운다.
static void
free_desc(int i)
{
  if (i >= NUM)
    panic("free_desc 1");
  if (disk.free[i])
    panic("free_desc 2");
  disk.desc[i].addr = 0;
  disk.desc[i].len = 0;
  disk.desc[i].flags = 0;
  disk.desc[i].next = 0;
  disk.free[i] = 1;
  wakeup(&disk.free[0]);
}

// 현재 서술자를 지우기 전에 다음 번호를 읽어 두고 체인 전체를 반환한다.
static void
free_chain(int i)
{
  while (1) {
    int flag = disk.desc[i].flags;
    int nxt = disk.desc[i].next;
    free_desc(i);
    if (flag & VRING_DESC_F_NEXT)
      i = nxt;
    else
      break;
  }
}

// 요청 하나에 쓸 서술자 세 개를 확보한다.
// 도중에 실패하면 이미 확보한 것도 돌려준다.
static int
alloc3_desc(int *idx)
{
  for (int i = 0; i < 3; i++) {
    idx[i] = alloc_desc();
    if (idx[i] < 0) {
      for (int j = 0; j < i; j++)
        free_desc(idx[j]);
      return -1;
    }
  }
  return 0;
}

// 버퍼 한 블록의 입출력을 요청하고 완료 인터럽트까지 기다린다.
void
virtio_disk_rw(struct buf *b, int write)
{
  // 파일 시스템의 블록 번호를 장치가 쓰는 512바이트 단위의 섹터 번호로 바꾼다.
  uint64 sector = b->blockno * (BSIZE / 512);

  acquire(&disk.vdisk_lock);

  // VirtIO 명세 5.2절에 따라 요청 헤더 → 데이터 → 결과 바이트 순서로 연결한다.

  // 세 개를 한꺼번에 얻을 수 없으면 다른 요청이
  // 서술자를 반환할 때까지 기다린다.
  int idx[3];
  while (1) {
    if (alloc3_desc(idx) == 0) {
      break;
    }
    sleep_prepare(&disk.free[0]);
    release(&disk.vdisk_lock);
    sleep();
    acquire(&disk.vdisk_lock);
  }

  // 첫 서술자에는 QEMU의 virtio-blk.c가 읽을 명령과 시작 섹터를 지정한다.

  struct virtio_blk_req *buf0 = &disk.ops[idx[0]];

  if (write)
    buf0->type = VIRTIO_BLK_T_OUT; // 디스크 쓰기
  else
    buf0->type = VIRTIO_BLK_T_IN; // 디스크 읽기
  buf0->reserved = 0;
  buf0->sector = sector;

  disk.desc[idx[0]].addr = (uint64)buf0;
  disk.desc[idx[0]].len = sizeof(struct virtio_blk_req);
  disk.desc[idx[0]].flags = VRING_DESC_F_NEXT;
  disk.desc[idx[0]].next = idx[1];

  disk.desc[idx[1]].addr = (uint64)b->data;
  disk.desc[idx[1]].len = BSIZE;
  if (write)
    disk.desc[idx[1]].flags = 0; // 장치가 메모리를 읽는다.
  else
    disk.desc[idx[1]].flags = VRING_DESC_F_WRITE; // 장치가 메모리에 쓴다.
  disk.desc[idx[1]].flags |= VRING_DESC_F_NEXT;
  disk.desc[idx[1]].next = idx[2];

  disk.info[idx[0]].status = 0xff; // 성공하면 장치가 0으로 덮어쓴다.
  disk.desc[idx[2]].addr = (uint64)&disk.info[idx[0]].status;
  disk.desc[idx[2]].len = 1;
  disk.desc[idx[2]].flags = VRING_DESC_F_WRITE; // 결과는 장치가 쓴다.
  disk.desc[idx[2]].next = 0;

  // 완료 처리기가 이 요청을 기다리는 버퍼를 찾을 수 있도록 연결한다.
  b->disk = 1;
  disk.info[idx[0]].b = b;

  // 요청 링의 다음 칸에 첫 서술자 번호를 넣는다.
  disk.avail->ring[disk.avail->idx % NUM] = idx[0];

  // 장치가 증가한 idx를 보기 전에 체인과 링 항목이 먼저 보여야 한다.
  io_fence();

  // 준비한 항목을 공개한다. 배열에 접근할 때만 NUM으로 나눈 나머지를 쓴다.
  disk.avail->idx += 1; // 순번 자체는 계속 증가한다.

  // 제출한 순번이 장치에 보인 뒤 레지스터로 알린다.
  io_fence();

  *R(VIRTIO_MMIO_QUEUE_NOTIFY) = 0; // 알릴 큐의 번호

  // 완료 처리기가 b->disk를 지울 때까지 버퍼 주소를 대기 채널로 삼는다.
  while (b->disk == 1) {
    sleep_prepare(b);
    release(&disk.vdisk_lock);
    sleep();
    acquire(&disk.vdisk_lock);
  }

  disk.info[idx[0]].b = 0;
  free_chain(idx[0]);

  release(&disk.vdisk_lock);
}

// 완료 링에 쌓인 요청을 한 번의 인터럽트에서 모두 처리한다.
void
virtio_disk_intr()
{
  acquire(&disk.vdisk_lock);

  // 장치가 다음 인터럽트를 보낼 수 있도록 현재 인터럽트를 먼저 확인한다.
  // 그사이 새 완료 항목이 도착하면 이번에 함께 처리해도 된다.
  // 다음 인터럽트에서 확인할 항목이 없어도 두 순번이 같아 바로 끝난다.
  *R(VIRTIO_MMIO_INTERRUPT_ACK) = *R(VIRTIO_MMIO_INTERRUPT_STATUS) & 0x3;

  io_fence();

  // 장치가 공개한 완료 순번과 드라이버가 확인한 순번이 같아질 때까지 따라간다.

  while (disk.used_idx != disk.used->idx) {
    io_fence();
    int id = disk.used->ring[disk.used_idx % NUM].id;

    if (disk.info[id].status != 0)
      panic("virtio_disk_intr status");

    struct buf *b = disk.info[id].b;
    b->disk = 0; // 장치가 버퍼 사용을 마쳤다.
    wakeup(b);

    disk.used_idx += 1;
  }

  release(&disk.vdisk_lock);
}
