// open의 접근 방식은 읽기 전용, 쓰기 전용, 읽기·쓰기 중 하나를 고른다.
// O_RDONLY의 값은 0이므로 단순 비트 검사로 읽기 가능 여부를 판단할 수 없다.
#define O_RDONLY 0x000
#define O_WRONLY 0x001
#define O_RDWR   0x002
// 접근 방식에 비트 OR로 더하는 옵션이다. O_CREATE는 파일이 없으면 만들고,
// O_TRUNC는 기존 일반 파일의 내용을 지워 길이를 0으로 만든다.
#define O_CREATE 0x200
#define O_TRUNC  0x400
