        #
        # 사용자 모드에서 커널로 진입하는 uservec와 사용자
        # 모드로 복귀하는 userret이다.
        #
        # kernel.ld는 이 코드를 페이지 경계에 배치한다. 커널과 각 프로세스는
        # 같은 물리 페이지를 같은 가상 주소(TRAMPOLINE)에 매핑한다.
        # 덕분에 satp를 바꾼 직후에도 다음 명령어를 같은
        # 위치에서 가져올 수 있다.
        #

#include "riscv.h"
#include "memlayout.h"

.section trampsec
.globl trampoline
trampoline:
.align 4
.globl uservec
uservec:    
	#
        # trap.c가 stvec에 등록한 진입점이다. 트랩 직후 권한은 이미 S 모드지만
        # 페이지 테이블과 스택 포인터는 여전히 사용자 프로그램의 것이다.
        #

        # 트랩 프레임 주소를 담을 레지스터가 필요하므로
        # 사용자 a0를 sscratch에 잠시 보관한다.
        csrw sscratch, a0

        # TRAPFRAME은 모든 프로세스에서 같은 가상 주소다.
        # 각 페이지 테이블은 이 주소를 자기 프로세스의 p->trapframe에 연결한다.
        li a0, TRAPFRAME
        
        # proc.h의 struct trapframe에 적힌 바이트 오프셋을 따라
        # 사용자 레지스터를 저장한다.
        sd ra, 40(a0)
        sd sp, 48(a0)
        sd gp, 56(a0)
        sd tp, 64(a0)
        sd t0, 72(a0)
        sd t1, 80(a0)
        sd t2, 88(a0)
        sd s0, 96(a0)
        sd s1, 104(a0)
        sd a1, 120(a0)
        sd a2, 128(a0)
        sd a3, 136(a0)
        sd a4, 144(a0)
        sd a5, 152(a0)
        sd a6, 160(a0)
        sd a7, 168(a0)
        sd s2, 176(a0)
        sd s3, 184(a0)
        sd s4, 192(a0)
        sd s5, 200(a0)
        sd s6, 208(a0)
        sd s7, 216(a0)
        sd s8, 224(a0)
        sd s9, 232(a0)
        sd s10, 240(a0)
        sd s11, 248(a0)
        sd t3, 256(a0)
        sd t4, 264(a0)
        sd t5, 272(a0)
        sd t6, 280(a0)

	# t0를 이미 저장했으므로 이를 이용해 사용자 a0도 제자리에 옮긴다.
        csrr t0, sscratch
        sd t0, 112(a0)

        # prepare_return()이 기록한 커널 스택의 위쪽 끝을 sp로 삼는다.
        ld sp, 8(a0)

        # tp를 현재 하트의 식별자로 바꿔 cpuid()가 읽을 수 있게 한다.
        ld tp, 32(a0)

        # 페이지 테이블 전환 후 호출할 usertrap()의 주소를 읽는다.
        ld t0, 16(a0)

        # 커널 페이지 테이블을 선택할 satp 값을 미리 읽는다.
        ld t1, 0(a0)

        # 앞선 사용자 페이지 테이블을 통한 메모리 접근과 이후
        # 주소 변환의 순서를 보장한다.
        sfence.vma zero, zero

        # 커널 페이지 테이블로 전환한다.
        csrw satp, t1

        # 이전 사용자 주소 변환이 TLB에 남지 않게 한다.
        sfence.vma zero, zero

        # 커널 스택과 주소 공간이 준비됐으므로 C 함수 usertrap()을 호출한다.
        jalr t0

.globl userret
userret:
        # usertrap()에서 돌아오거나 forkret()에서 처음 진입한다.
        # 두 경로 모두 a0로 사용자 페이지 테이블의 satp 값을 전달한다.

        # 이 하트에서 처음 실행하는 프로그램일 수도 있다. 메모리에 기록한 코드가
        # 이후 명령어 인출에 반영되게 한다.
        fence.i

        # satp 변경 전후에 주소 변환을 동기화하고
        # 사용자 페이지 테이블로 전환한다.
        sfence.vma zero, zero
        csrw satp, a0
        sfence.vma zero, zero

        li a0, TRAPFRAME

        # a0는 트랩 프레임의 기준 주소로 계속 사용하므로
        # 다른 레지스터부터 복원한다.
        ld ra, 40(a0)
        ld sp, 48(a0)
        ld gp, 56(a0)
        ld tp, 64(a0)
        ld t0, 72(a0)
        ld t1, 80(a0)
        ld t2, 88(a0)
        ld s0, 96(a0)
        ld s1, 104(a0)
        ld a1, 120(a0)
        ld a2, 128(a0)
        ld a3, 136(a0)
        ld a4, 144(a0)
        ld a5, 152(a0)
        ld a6, 160(a0)
        ld a7, 168(a0)
        ld s2, 176(a0)
        ld s3, 184(a0)
        ld s4, 192(a0)
        ld s5, 200(a0)
        ld s6, 208(a0)
        ld s7, 216(a0)
        ld s8, 224(a0)
        ld s9, 232(a0)
        ld s10, 240(a0)
        ld s11, 248(a0)
        ld t3, 256(a0)
        ld t4, 264(a0)
        ld t5, 272(a0)
        ld t6, 280(a0)

	# 마지막으로 a0를 복원한다. 시스템 호출이라면 여기에 반환값이 들어 있다.
        ld a0, 112(a0)
        
        # prepare_return()이 설정한 sstatus와 sepc에 따라
        # 사용자 모드로 돌아간다.
        sret
