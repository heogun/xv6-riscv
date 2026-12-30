#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/param.h"

// Kernighan과 Ritchie의 The C Programming Language
// 제2판 8.7절에 나온 메모리 할당기다.
// 빈 블록을 주소 순서의 원형 연결 리스트로 관리하며 크기는 Header 단위로 센다.

typedef long Align;

// 각 블록은 헤더 한 개와 사용자 영역으로 구성된다.
// size는 헤더까지 포함한 크기다.
// ptr은 블록이 비어 있을 때 다음 빈 블록을 가리킨다. Align은 정렬을 보장한다.
union header {
  struct {
    union header *ptr;
    uint size;
  } s;
  Align x;
};

typedef union header Header;

static Header base;
static Header *freep;

// 사용자가 받은 주소에서 헤더 하나만큼 뒤로 가면 블록의 크기를 알 수 있다.
void
free(void *ap)
{
  Header *bp, *p;

  bp = (Header *)ap - 1;
  // 주소 순서에 맞는 삽입 위치를 찾는다. 가장 큰 주소에서 가장 작은 주소로
  // 돌아가는 지점에서는 양쪽 바깥 범위가 모두 삽입 후보가 된다.
  for (p = freep; !(bp > p && bp < p->s.ptr); p = p->s.ptr)
    if (p >= p->s.ptr && (bp > p || bp < p->s.ptr))
      break;
  // 주소가 맞닿은 빈 블록이 있으면 뒤쪽부터 합치고 이어서 앞쪽도 합친다.
  if (bp + bp->s.size == p->s.ptr) {
    bp->s.size += p->s.ptr->s.size;
    bp->s.ptr = p->s.ptr->s.ptr;
  } else
    bp->s.ptr = p->s.ptr;
  if (p + p->s.size == bp) {
    p->s.size += bp->s.size;
    p->s.ptr = bp->s.ptr;
  } else
    p->s.ptr = bp;
  freep = p;
}

// 빈 블록이 부족하면 sbrk로 힙을 늘린 다음 free를 통해 기존 목록에 편입한다.
static Header *
morecore(uint nu)
{
  char *p;
  Header *hp;

  // 작은 요청마다 시스템 호출을 하지 않도록
  // 최소 4096개의 Header 단위로 확보한다.
  if (nu < 4096)
    nu = 4096;
  p = sbrk(nu * sizeof(Header));
  if (p == SBRK_ERROR)
    return 0;
  hp = (Header *)p;
  hp->s.size = nu;
  free((void *)(hp + 1));
  return freep;
}

// 요청을 담을 수 있는 첫 빈 블록을 찾아 헤더 다음 주소를 반환한다.
void *
malloc(uint nbytes)
{
  Header *p, *prevp;
  uint nunits;

  // 요청한 바이트 수를 Header 크기로 올림한 뒤 헤더 자체의 한 단위를 더한다.
  nunits = (nbytes + sizeof(Header) - 1) / sizeof(Header) + 1;
  if ((prevp = freep) == 0) {
    // 크기 0인 기준 노드가 자신을 가리키게 해 빈 목록도 같은 방식으로 순회한다.
    base.s.ptr = freep = prevp = &base;
    base.s.size = 0;
  }
  for (p = prevp->s.ptr;; prevp = p, p = p->s.ptr) {
    if (p->s.size >= nunits) {
      if (p->s.size == nunits)
        prevp->s.ptr = p->s.ptr;
      else {
        // 큰 블록의 뒤쪽만 떼어 주면 앞에 남은 블록의 연결을 고칠 필요가 없다.
        p->s.size -= nunits;
        p += p->s.size;
        p->s.size = nunits;
      }
      freep = prevp;
      return (void *)(p + 1);
    }
    // 한 바퀴를 다 돌아도 맞는 블록이 없을 때만 힙을 늘린다.
    if (p == freep)
      if ((p = morecore(nunits)) == 0)
        return 0;
  }
}
