// sbrk 계열은 실패하면 포인터로 변환한 -1을 반환한다.
// malloc의 실패 값 0과 구분한다.
#define SBRK_ERROR ((char *)-1)

struct stat;

// 시스템 호출. user/usys.pl이 아래 이름에 대응하는 어셈블리 진입점을 생성한다.
int fork(void);
int exit(int) __attribute__((noreturn));
int wait(int *);
int pipe(int *);
int write(int, const void *, int);
int read(int, void *, int);
int close(int);
int kill(int);
int exec(const char *, char **);
int open(const char *, int);
int mknod(const char *, short, short);
int unlink(const char *);
int fstat(int fd, struct stat *);
int link(const char *, const char *);
int mkdir(const char *);
int chdir(const char *);
int dup(int);
int getpid(void);
// sbrk와 sbrklazy가 할당 방식을 두 번째 인자로 전달하는 공통 진입점이다.
char *sys_sbrk(int, int);
int pause(int);
int uptime(void);
int sync(void);

// ulib.c — 사용자 공간에서 구현한 파일 속성 조회, 문자열 처리, 메모리 연산
int stat(const char *, struct stat *);
char *strcpy(char *, const char *);
void *memmove(void *, const void *, int);
char *strchr(const char *, char c);
int strcmp(const char *, const char *);
char *gets(char *, int max);
uint strlen(const char *);
void *memset(void *, int, uint);
int atoi(const char *);
int memcmp(const void *, const void *, uint);
void *memcpy(void *, const void *, uint);
char *sbrk(int);
char *sbrklazy(int);

// printf.c — 형식 지정자와 인자 타입이 맞는지 컴파일러가 검사한다.
void fprintf(int, const char *, ...) __attribute__((format(printf, 2, 3)));
void printf(const char *, ...) __attribute__((format(printf, 1, 2)));

// umalloc.c — sbrk로 확보한 메모리를 작은 블록으로 나누어 관리한다.
void *malloc(uint);
void free(void *);
