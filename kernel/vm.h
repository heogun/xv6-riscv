// sbrk로 힙을 늘릴 때 물리 페이지를 언제 확보할지 정한다.
// EAGER는 호출 즉시, LAZY는 해당 페이지에 처음 접근할 때 할당한다.
#define SBRK_EAGER 1
#define SBRK_LAZY  2
