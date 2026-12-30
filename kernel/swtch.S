# 커널 문맥 교환. 저장 순서는 proc.h의 struct context와 일치해야 한다.
#
#   void swtch(struct context *old, struct context *new);
# 현재 문맥을 a0가 가리키는 old에 저장하고 a1이 가리키는 new를 불러온다.
# 호출 규약상 보존할 레지스터와 복귀 주소, 스택 포인터만 있으면 된다.


.globl swtch
swtch:
        sd ra, 0(a0)
        sd sp, 8(a0)
        sd s0, 16(a0)
        sd s1, 24(a0)
        sd s2, 32(a0)
        sd s3, 40(a0)
        sd s4, 48(a0)
        sd s5, 56(a0)
        sd s6, 64(a0)
        sd s7, 72(a0)
        sd s8, 80(a0)
        sd s9, 88(a0)
        sd s10, 96(a0)
        sd s11, 104(a0)

        ld ra, 0(a1)
        ld sp, 8(a1)
        ld s0, 16(a1)
        ld s1, 24(a1)
        ld s2, 32(a1)
        ld s3, 40(a1)
        ld s4, 48(a1)
        ld s5, 56(a1)
        ld s6, 64(a1)
        ld s7, 72(a1)
        ld s8, 80(a1)
        ld s9, 88(a1)
        ld s10, 96(a1)
        ld s11, 104(a1)
        
        # 새로 불러온 ra로 점프한다.
        # 처음 실행하는 프로세스라면 forkret에서 시작한다.
        ret

	
