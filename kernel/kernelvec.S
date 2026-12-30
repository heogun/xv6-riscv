        #
        # 커널이 슈퍼바이저 모드에서 실행 중일 때 트랩이 발생하면 여기로 온다.
        #
        # 이미 커널 스택을 쓰고 있으므로 현재 스택에 레지스터를 보관한다.
        # kerneltrap()에서 돌아오면 중단된 명령 흐름을 복원한다.
        #
.globl kerneltrap
.globl kernelvec
.align 4
kernelvec:
        # 레지스터 저장 공간을 확보하고 스택의 16바이트 정렬을 유지한다.
        addi sp, sp, -256

        # C 함수 호출로 바뀔 수 있는 레지스터를 보존한다.
        # s0~s11은 호출받은 함수가 보존한다.
        sd ra, 0(sp)
        # sd sp, 8(sp)
        sd gp, 16(sp)
        # sd tp, 24(sp)
        sd t0, 32(sp)
        sd t1, 40(sp)
        sd t2, 48(sp)
        sd a0, 72(sp)
        sd a1, 80(sp)
        sd a2, 88(sp)
        sd a3, 96(sp)
        sd a4, 104(sp)
        sd a5, 112(sp)
        sd a6, 120(sp)
        sd a7, 128(sp)
        sd t3, 216(sp)
        sd t4, 224(sp)
        sd t5, 232(sp)
        sd t6, 240(sp)

        # trap.c에서 인터럽트 원인을 판별하고 처리한다.
        call kerneltrap

        # 트랩 직전의 레지스터 값을 복원한다.
        ld ra, 0(sp)
        # ld sp, 8(sp)
        ld gp, 16(sp)
        # 처리 도중 다른 하트로 옮겨갈 수 있으므로
        # 현재 하트 번호인 tp는 복원하지 않는다.
        ld t0, 32(sp)
        ld t1, 40(sp)
        ld t2, 48(sp)
        ld a0, 72(sp)
        ld a1, 80(sp)
        ld a2, 88(sp)
        ld a3, 96(sp)
        ld a4, 104(sp)
        ld a5, 112(sp)
        ld a6, 120(sp)
        ld a7, 128(sp)
        ld t3, 216(sp)
        ld t4, 224(sp)
        ld t5, 232(sp)
        ld t6, 240(sp)

        addi sp, sp, 256

        # sepc가 가리키는 커널 코드로 돌아간다.
        sret
