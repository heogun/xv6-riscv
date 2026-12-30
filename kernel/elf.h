// exec가 실행 파일을 읽을 때 사용하는 ELF 형식이다.
// 필드 순서와 크기가 파일 배치와 일치해야 한다.

#define ELF_MAGIC 0x464C457FU // 리틀 엔디언 바이트열 7f 45 4c 46

// 파일 헤더의 entry는 실행 시작 주소, phoff와 phnum은
// 프로그램 헤더의 위치와 개수다.
struct elfhdr {
  uint magic; // ELF_MAGIC과 일치해야 한다.
  uchar elf[12];
  ushort type;
  ushort machine;
  uint version;
  uint64 entry;
  uint64 phoff;
  uint64 shoff;
  uint flags;
  ushort ehsize;
  ushort phentsize;
  ushort phnum;
  ushort shentsize;
  ushort shnum;
  ushort shstrndx;
};

// 프로그램 헤더 하나가 세그먼트 하나를 설명한다.
// 파일의 off에서 filesz바이트를 읽어
// 가상 주소 vaddr에 놓고, memsz까지 남은 부분은 0으로 채운다.
struct proghdr {
  uint32 type;
  uint32 flags;
  uint64 off;
  uint64 vaddr;
  uint64 paddr;
  uint64 filesz;
  uint64 memsz;
  uint64 align;
};

// 메모리에 적재할 세그먼트를 나타내는 type 값
#define ELF_PROG_LOAD 1

// 세그먼트의 실행·쓰기·읽기 권한을 나타내는 flags 비트
#define ELF_PROG_FLAG_EXEC  1
#define ELF_PROG_FLAG_WRITE 2
#define ELF_PROG_FLAG_READ  4
