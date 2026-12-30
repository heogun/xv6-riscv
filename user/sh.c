// 셸은 입력 한 줄을 명령 트리로 해석한다.
// 실행 단계에서는 프로세스를 만들고 파일 디스크립터를 연결한다.

#include "kernel/types.h"
#include "user/user.h"
#include "kernel/fcntl.h"

// 모든 노드의 첫 필드는 type이다. 공통 포인터로 전달하고
// 종류를 확인한 뒤 구체적인 구조체로 바꾼다.
#define EXEC  1
#define REDIR 2
#define PIPE  3
#define LIST  4
#define BACK  5

#define MAXARGS 10

struct cmd {
  int type;
};

// 파싱 중에는 입력을 고치지 않는다. argv는 각 인자의 첫 글자를,
// eargv는 마지막 글자 바로 다음 위치를 가리킨다.
struct execcmd {
  int type;
  char *argv[MAXARGS];
  char *eargv[MAXARGS];
};

// 하위 명령을 실행하기 전에 fd를 file로 바꾼다.
// efile은 파일 이름이 끝나는 위치다.
struct redircmd {
  int type;
  struct cmd *cmd;
  char *file;
  char *efile;
  int mode;
  int fd;
};

struct pipecmd {
  int type;
  struct cmd *left;
  struct cmd *right;
};

struct listcmd {
  int type;
  struct cmd *left;
  struct cmd *right;
};

struct backcmd {
  int type;
  struct cmd *cmd;
};

int fork1(void); // fork 실패 시 오류를 출력하고 종료한다.
void panic(char *) __attribute__((noreturn));
struct cmd *parsecmd(char *);
void runcmd(struct cmd *) __attribute__((noreturn));

// 명령 트리의 종류에 따라 재귀적으로 실행한다.
// exec에 성공하거나 exit하므로 호출한 곳에 돌아가지 않는다.
void
runcmd(struct cmd *cmd)
{
  int p[2];
  struct backcmd *bcmd;
  struct execcmd *ecmd;
  struct listcmd *lcmd;
  struct pipecmd *pcmd;
  struct redircmd *rcmd;

  if (cmd == 0)
    exit(1);

  switch (cmd->type) {
  default:
    panic("runcmd");

  case EXEC:
    ecmd = (struct execcmd *)cmd;
    if (ecmd->argv[0] == 0)
      exit(1);
    // exec에 성공하면 이 프로세스의 프로그램이 교체된다.
    // 아래 줄은 실패했을 때만 실행된다.
    exec(ecmd->argv[0], ecmd->argv);
    fprintf(2, "exec %s failed\n", ecmd->argv[0]);
    break;

  case REDIR:
    rcmd = (struct redircmd *)cmd;
    // open은 가장 작은 빈 번호를 준다.
    // 표준 입력(0)이나 출력(1)을 먼저 닫아 그 번호를 재사용한다.
    close(rcmd->fd);
    if (open(rcmd->file, rcmd->mode) < 0) {
      fprintf(2, "open %s failed\n", rcmd->file);
      exit(1);
    }
    runcmd(rcmd->cmd);
    break;

  case LIST:
    lcmd = (struct listcmd *)cmd;
    // 세미콜론 왼쪽 명령이 끝날 때까지 기다린 뒤
    // 현재 프로세스에서 오른쪽을 실행한다.
    if (fork1() == 0)
      runcmd(lcmd->left);
    wait(0);
    runcmd(lcmd->right);
    break;

  case PIPE:
    pcmd = (struct pipecmd *)cmd;
    if (pipe(p) < 0)
      panic("pipe");
    // 왼쪽 자식의 표준 출력을 파이프 쓰기 끝으로 바꾼다.
    if (fork1() == 0) {
      close(1);
      dup(p[1]);
      close(p[0]);
      close(p[1]);
      runcmd(pcmd->left);
    }
    // 오른쪽 자식의 표준 입력을 읽기 끝으로 바꾼다.
    // 두 자식은 동시에 실행할 수 있다.
    if (fork1() == 0) {
      close(0);
      dup(p[0]);
      close(p[0]);
      close(p[1]);
      runcmd(pcmd->right);
    }
    // 부모가 쓰기 끝을 잡고 있으면 오른쪽이 EOF를 받지 못한다.
    // 기다리기 전에 양쪽을 닫는다.
    close(p[0]);
    close(p[1]);
    wait(0);
    wait(0);
    break;

  case BACK:
    bcmd = (struct backcmd *)cmd;
    // 백그라운드 명령은 새 자식에게 맡긴다.
    // 여기서는 기다리지 않아 셸이 다음 입력을 받을 수 있다.
    if (fork1() == 0)
      runcmd(bcmd->cmd);
    break;
  }
  exit(0);
}

// 프롬프트는 표준 오류로 보내고 명령 한 줄은 표준 입력에서 받는다.
int
getcmd(char *buf, int nbuf)
{
  write(2, "$ ", 2);
  memset(buf, 0, nbuf);
  gets(buf, nbuf);
  if (buf[0] == 0) // 더 읽을 입력이 없다.
    return -1;
  return 0;
}

// 셸 본체는 입력을 반복해서 읽는다.
// 일반 명령을 실행하는 자식이 끝나도 셸은 남는다.
int
main(void)
{
  static char buf[100];
  int fd;

  // 표준 입력·출력·오류 중 비어 있는 번호를 콘솔로 채운다.
  // 3 이상을 받으면 모두 채운 상태다.
  while ((fd = open("console", O_RDWR)) >= 0) {
    if (fd >= 3) {
      close(fd);
      break;
    }
  }

  // 앞쪽 공백과 탭을 건너뛴 뒤 내장 명령 cd와 외부 명령을 구분한다.
  while (getcmd(buf, sizeof(buf)) >= 0) {
    char *cmd = buf;
    while (*cmd == ' ' || *cmd == '\t')
      cmd++;
    if (*cmd == '\n') // 빈 줄은 건너뛴다.
      continue;
    if (cmd[0] == 'c' && cmd[1] == 'd' && cmd[2] == ' ') {
      // 작업 디렉터리는 프로세스별 상태다.
      // 다음 명령에도 적용하려면 셸 자신이 바꿔야 한다.
      cmd[strlen(cmd) - 1] = 0; // 경로 끝의 줄바꿈 제거
      if (chdir(cmd + 3) < 0)
        fprintf(2, "cannot cd %s\n", cmd + 3);
    } else {
      if (fork1() == 0)
        runcmd(parsecmd(cmd));
      wait(0);
    }
  }
  exit(0);
}

// 명령을 처리하다 복구할 수 없는 오류를 만나면 현재 프로세스만 종료한다.
void
panic(char *s)
{
  fprintf(2, "%s\n", s);
  exit(1);
}

// 모든 분기에서 fork 실패 처리를 반복하지 않도록 한곳에 모은다.
int
fork1(void)
{
  int pid;

  pid = fork();
  if (pid == -1)
    panic("fork");
  return pid;
}

//PAGEBREAK!
// 명령 트리의 노드를 만드는 함수들이다. 각 노드의 공통 필드 type을 먼저 정한다.

// 프로그램 이름과 인자를 담을 빈 실행 노드를 만든다.
struct cmd *
execcmd(void)
{
  struct execcmd *cmd;

  cmd = malloc(sizeof(*cmd));
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = EXEC;
  return (struct cmd *)cmd;
}

// 기존 명령을 감싸 어느 파일을 어떤 모드로 열어 어느 번호에 연결할지 기록한다.
struct cmd *
redircmd(struct cmd *subcmd, char *file, char *efile, int mode, int fd)
{
  struct redircmd *cmd;

  cmd = malloc(sizeof(*cmd));
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = REDIR;
  cmd->cmd = subcmd;
  cmd->file = file;
  cmd->efile = efile;
  cmd->mode = mode;
  cmd->fd = fd;
  return (struct cmd *)cmd;
}

// 왼쪽의 출력을 오른쪽의 입력으로 보낼 파이프 노드를 만든다.
struct cmd *
pipecmd(struct cmd *left, struct cmd *right)
{
  struct pipecmd *cmd;

  cmd = malloc(sizeof(*cmd));
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = PIPE;
  cmd->left = left;
  cmd->right = right;
  return (struct cmd *)cmd;
}

// 왼쪽이 끝나면 오른쪽을 실행할 순차 실행 노드를 만든다.
struct cmd *
listcmd(struct cmd *left, struct cmd *right)
{
  struct listcmd *cmd;

  cmd = malloc(sizeof(*cmd));
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = LIST;
  cmd->left = left;
  cmd->right = right;
  return (struct cmd *)cmd;
}

// 하위 명령을 기다리지 않고 실행하도록 표시한다.
struct cmd *
backcmd(struct cmd *subcmd)
{
  struct backcmd *cmd;

  cmd = malloc(sizeof(*cmd));
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = BACK;
  cmd->cmd = subcmd;
  return (struct cmd *)cmd;
}
//PAGEBREAK!
// 명령줄을 작은 단위인 토큰으로 나눠 재귀적으로 해석한다.

char whitespace[] = " \t\r\n\v";
char symbols[] = "<|>&;()";

// *ps부터 토큰 하나를 소비하고 다음 위치로 전진한다. es는 입력의 끝이다.
// 요청하면 토큰 범위 [q, eq)를 돌려준다.
// 일반 단어는 a, 두 글자 기호 >>는 +로 구분한다.
int
gettoken(char **ps, char *es, char **q, char **eq)
{
  char *s;
  int ret;

  s = *ps;
  while (s < es && strchr(whitespace, *s))
    s++;
  if (q)
    *q = s;
  ret = *s;
  switch (*s) {
  case 0:
    break;
  case '|':
  case '(':
  case ')':
  case ';':
  case '&':
  case '<':
    s++;
    break;
  case '>':
    s++;
    if (*s == '>') {
      ret = '+';
      s++;
    }
    break;
  default:
    ret = 'a';
    while (s < es && !strchr(whitespace, *s) && !strchr(symbols, *s))
      s++;
    break;
  }
  if (eq)
    *eq = s;

  while (s < es && strchr(whitespace, *s))
    s++;
  *ps = s;
  return ret;
}

// 공백만 건너뛰고 다음 문자가 toks 안에 있는지 확인한다.
// 기호 자체는 소비하지 않는다.
int
peek(char **ps, char *es, char *toks)
{
  char *s;

  s = *ps;
  while (s < es && strchr(whitespace, *s))
    s++;
  *ps = s;
  return *s && strchr(toks, *s);
}

struct cmd *parseline(char **, char *);
struct cmd *parsepipe(char **, char *);
struct cmd *parseexec(char **, char *);
struct cmd *nulterminate(struct cmd *);

// 한 줄을 트리로 만들고 해석하지 못한 문자가 남았는지 검사한 뒤
// 각 문자열의 끝을 표시한다.
struct cmd *
parsecmd(char *s)
{
  char *es;
  struct cmd *cmd;

  es = s + strlen(s);
  cmd = parseline(&s, es);
  peek(&s, es, "");
  if (s != es) {
    fprintf(2, "leftovers: %s\n", s);
    panic("syntax");
  }
  nulterminate(cmd);
  return cmd;
}

// 파이프라인을 먼저 묶는다.
// &는 앞 명령을 감싸고 세미콜론 뒤의 나머지는 다시 한 줄로 해석한다.
struct cmd *
parseline(char **ps, char *es)
{
  struct cmd *cmd;

  cmd = parsepipe(ps, es);
  while (peek(ps, es, "&")) {
    gettoken(ps, es, 0, 0);
    cmd = backcmd(cmd);
  }
  if (peek(ps, es, ";")) {
    gettoken(ps, es, 0, 0);
    cmd = listcmd(cmd, parseline(ps, es));
  }
  return cmd;
}

// 파이프가 여러 개면 첫 기호에서 나눈 뒤 오른쪽을 재귀적으로 해석한다.
// 예를 들어 a | b | c는 a | (b | c)로 묶인다.
struct cmd *
parsepipe(char **ps, char *es)
{
  struct cmd *cmd;

  cmd = parseexec(ps, es);
  if (peek(ps, es, "|")) {
    gettoken(ps, es, 0, 0);
    cmd = pipecmd(cmd, parsepipe(ps, es));
  }
  return cmd;
}

// 리다이렉션 기호마다 파일 이름 하나를 읽어 기존 명령을 감싼다.
struct cmd *
parseredirs(struct cmd *cmd, char **ps, char *es)
{
  int tok;
  char *q, *eq;

  while (peek(ps, es, "<>")) {
    tok = gettoken(ps, es, 0, 0);
    if (gettoken(ps, es, &q, &eq) != 'a')
      panic("missing file for redirection");
    switch (tok) {
    case '<':
      cmd = redircmd(cmd, q, eq, O_RDONLY, 0);
      break;
    case '>':
      cmd = redircmd(cmd, q, eq, O_WRONLY | O_CREATE | O_TRUNC, 1);
      break;
    case '+': // >>는 기존 내용을 자르지 않는다. 파일 끝으로 이동하지도 않는다.
      cmd = redircmd(cmd, q, eq, O_WRONLY | O_CREATE, 1);
      break;
    }
  }
  return cmd;
}

// 괄호 안을 한 줄처럼 해석하고 닫는 괄호 뒤의
// 리다이렉션을 묶음 전체에 적용한다.
struct cmd *
parseblock(char **ps, char *es)
{
  struct cmd *cmd;

  if (!peek(ps, es, "("))
    panic("parseblock");
  gettoken(ps, es, 0, 0);
  cmd = parseline(ps, es);
  if (!peek(ps, es, ")"))
    panic("syntax - missing )");
  gettoken(ps, es, 0, 0);
  cmd = parseredirs(cmd, ps, es);
  return cmd;
}

// 실행할 명령과 인자를 모은다.
// 단어 앞뒤에 끼어 있는 리다이렉션은 별도 노드로 분리한다.
struct cmd *
parseexec(char **ps, char *es)
{
  char *q, *eq;
  int tok, argc;
  struct execcmd *cmd;
  struct cmd *ret;

  if (peek(ps, es, "("))
    return parseblock(ps, es);

  ret = execcmd();
  cmd = (struct execcmd *)ret;

  argc = 0;
  ret = parseredirs(ret, ps, es);
  while (!peek(ps, es, "|)&;")) {
    if ((tok = gettoken(ps, es, &q, &eq)) == 0)
      break;
    if (tok != 'a')
      panic("syntax");
    cmd->argv[argc] = q;
    cmd->eargv[argc] = eq;
    argc++;
    if (argc >= MAXARGS)
      panic("too many args");
    ret = parseredirs(ret, ps, es);
  }
  cmd->argv[argc] = 0;
  cmd->eargv[argc] = 0;
  return ret;
}

// 트리가 완성된 뒤에만 원본 입력을 수정한다.
// 각 인자와 파일 이름의 끝에 널 문자를 써서
// exec와 open이 그대로 받을 수 있는 문자열로 만든다.
struct cmd *
nulterminate(struct cmd *cmd)
{
  int i;
  struct backcmd *bcmd;
  struct execcmd *ecmd;
  struct listcmd *lcmd;
  struct pipecmd *pcmd;
  struct redircmd *rcmd;

  if (cmd == 0)
    return 0;

  switch (cmd->type) {
  case EXEC:
    ecmd = (struct execcmd *)cmd;
    for (i = 0; ecmd->argv[i]; i++)
      *ecmd->eargv[i] = 0;
    break;

  case REDIR:
    rcmd = (struct redircmd *)cmd;
    nulterminate(rcmd->cmd);
    *rcmd->efile = 0;
    break;

  case PIPE:
    pcmd = (struct pipecmd *)cmd;
    nulterminate(pcmd->left);
    nulterminate(pcmd->right);
    break;

  case LIST:
    lcmd = (struct listcmd *)cmd;
    nulterminate(lcmd->left);
    nulterminate(lcmd->right);
    break;

  case BACK:
    bcmd = (struct backcmd *)cmd;
    nulterminate(bcmd->cmd);
    break;
  }
  return cmd;
}
