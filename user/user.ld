/* 각 사용자 프로그램을 독립된 가상 주소 공간의 0번 주소부터 배치한다. */
OUTPUT_ARCH( "riscv" )

SECTIONS
{
 . = 0x0;
 
  .text : {
    *(.text .text.*)
  }

  .rodata : {
    . = ALIGN(16);
    *(.srodata .srodata.*) /* 작은 읽기 전용 데이터도 함께 배치한다. */
    . = ALIGN(16);
    *(.rodata .rodata.*)
  }

  .eh_frame : {
       *(.eh_frame)
       *(.eh_frame.*)
   }

  /* 코드와 다른 권한을 줄 수 있게 쓰기 영역을 새 페이지에서 시작한다. */
  . = ALIGN(0x1000);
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

  /* 프로그램의 정적 영역이 끝나는 주소를 end 심벌로 제공한다. */
  PROVIDE(end = .);
}
