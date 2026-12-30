        # QEMU의 -kernel 옵션은 커널을 0x80000000에 적재한다.
        # kernel.ld가 이 주소에 놓은 _entry에서 모든 하트가 실행을 시작한다.
.section .text
.global _entry
_entry:
        # C 함수를 호출할 수 있도록 start.c의 stack0을 하트마다 4 KiB씩 나눈다.
        # 스택은 낮은 주소 쪽으로 자라므로 sp는 자기 구역의 끝을 가리킨다.
        # sp = stack0 + (hartid + 1) * 4096
        la sp, stack0
        li a0, 1024*4
        csrr a1, mhartid
        addi a1, a1, 1
        mul a0, a0, a1
        add sp, sp, a0
        # 머신 모드에서 start()로 진입한다. 정상 경로에서는 돌아오지 않는다.
        call start
spin:
        j spin
