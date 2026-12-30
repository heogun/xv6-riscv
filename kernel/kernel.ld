/* 커널 진입점과 메모리 배치를 정한다. vm.c와 kalloc.c가 경계 심벌을 쓴다. */
OUTPUT_ARCH( "riscv" )
ENTRY( _entry )

SECTIONS
{
  /* QEMU가 부팅할 때 점프하는 0x80000000에 entry.S의 _entry를 배치한다. */
  . = 0x80000000;

  .text : {
    kernel/entry.o(_entry)
    *(.text .text.*)
    /* 두 주소 공간에 매핑할 트램펄린을 한 페이지로 분리한다. */
    . = ALIGN(0x1000);
    _trampoline = .;
    *(trampsec)
    . = ALIGN(0x1000);
    ASSERT(. - _trampoline == 0x1000, "error: trampoline larger than one page");
    /* etext 앞은 실행 가능한 코드, 뒤는 쓰기 가능한 영역으로 매핑한다. */
    PROVIDE(etext = .);
  }

  .rodata : {
    . = ALIGN(16);
    *(.srodata .srodata.*) /* 작은 읽기 전용 데이터도 여기에 모은다. */
    . = ALIGN(16);
    *(.rodata .rodata.*)
  }

  .data : {
    . = ALIGN(16);
    *(.sdata .sdata.*) /* 초기값이 있는 작은 전역 변수 */
    . = ALIGN(16);
    *(.data .data.*)
  }

  .bss : {
    . = ALIGN(16);
    *(.sbss .sbss.*) /* 0으로 초기화할 작은 전역 변수 */
    . = ALIGN(16);
    *(.bss .bss.*)
  }

  /* kinit()은 end를 페이지 경계로 올림한 곳부터 할당한다. */
  PROVIDE(end = .);
}
