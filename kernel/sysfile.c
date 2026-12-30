// 파일 시스템 호출의 진입점이다. 사용자 인자를 검사하고 파일 디스크립터를
// 커널의 file 구조체로 바꾼 뒤 file.c와 fs.c의 연산을 조합한다.

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "stat.h"
#include "spinlock.h"
#include "proc.h"
#include "fs.h"
#include "sleeplock.h"
#include "file.h"
#include "fcntl.h"

// n번째 인자가 현재 프로세스에서 열린 파일 디스크립터인지 확인한다.
// 호출자가 요청한 경우에만 번호와 file 포인터를 각각 돌려준다.
static int
argfd(int n, int *pfd, struct file **pf)
{
  int fd;
  struct file *f;

  argint(n, &fd);
  if (fd < 0 || fd >= NOFILE || (f = myproc()->ofile[fd]) == 0)
    return -1;
  if (pfd)
    *pfd = fd;
  if (pf)
    *pf = f;
  return 0;
}

// 번호가 가장 작은 빈 칸에 파일을 연결한다. 성공하면 호출자가 갖고 있던 참조를
// 디스크립터가 이어받는다. 실패하면 호출자가 참조를 정리해야 한다.
static int
fdalloc(struct file *f)
{
  int fd;
  struct proc *p = myproc();

  for (fd = 0; fd < NOFILE; fd++) {
    if (p->ofile[fd] == 0) {
      p->ofile[fd] = f;
      return fd;
    }
  }
  return -1;
}

// 같은 열린 파일을 새 번호로도 접근할 수 있게 하고 참조 수를 하나 늘린다.
uint64
sys_dup(void)
{
  struct file *f;
  int fd;

  if (argfd(0, 0, &f) < 0)
    return -1;
  if ((fd = fdalloc(f)) < 0)
    return -1;
  filedup(f);
  return fd;
}

// 파일 디스크립터, 사용자 목적지 주소, 요청 길이를 꺼내 읽기 연산에 넘긴다.
uint64
sys_read(void)
{
  struct file *f;
  int n;
  uint64 p;

  argaddr(1, &p);
  argint(2, &n);
  if (argfd(0, 0, &f) < 0)
    return -1;
  return fileread(f, p, n);
}

// 사용자 버퍼를 실제로 읽는 단계에서 주소를 검사하도록 파일 계층에 전달한다.
uint64
sys_write(void)
{
  struct file *f;
  int n;
  uint64 p;

  argaddr(1, &p);
  argint(2, &n);
  if (argfd(0, 0, &f) < 0)
    return -1;

  return filewrite(f, p, n);
}

// 디스크립터 칸을 먼저 비운 뒤 열린 파일에 대한 참조를 놓는다.
uint64
sys_close(void)
{
  int fd;
  struct file *f;

  if (argfd(0, &fd, &f) < 0)
    return -1;
  myproc()->ofile[fd] = 0;
  fileclose(f);
  return 0;
}

// 열린 파일의 속성을 사용자가 지정한 stat 버퍼에 복사한다.
uint64
sys_fstat(void)
{
  struct file *f;
  uint64 st; // 사용자 공간의 stat 구조체 주소

  argaddr(1, &st);
  if (argfd(0, 0, &f) < 0)
    return -1;
  return filestat(f, st);
}

// old와 같은 아이노드를 가리키는 새 이름 new를 만든다.
// 파일 내용은 복사하지 않는다.
uint64
sys_link(void)
{
  char name[DIRSIZ], new[MAXPATH], old[MAXPATH];
  struct inode *dp, *ip;

  if (argstr(0, old, MAXPATH) < 0 || argstr(1, new, MAXPATH) < 0)
    return -1;

  begin_op();
  if ((ip = namei(old)) == 0) {
    end_op();
    return -1;
  }

  ilock(ip);
  if (ip->type == T_DIR) {
    iunlockput(ip);
    end_op();
    return -1;
  }

  if (ip->nlink >= NLINK_MAX) {
    iunlockput(ip);
    end_op();
    return -1;
  }

  // 새 경로를 탐색하는 동안에도 대상이 사라지지 않도록 먼저 링크 수를 늘린다.
  ip->nlink++;
  iupdate(ip);
  iunlock(ip);

  if ((dp = nameiparent(new, name)) == 0)
    goto bad;
  ilock(dp);
  // 경로를 찾은 뒤 잠그기 전에 부모가 삭제됐을 수 있다. 고립된 디렉터리에
  // 이름을 추가하면 나중에 디렉터리 내용만 지워지고 대상의 링크 수는 남는다.
  // 아래 create()도 같은 이유로 nlink를 다시 확인한다.
  if (dp->nlink == 0) {
    iunlockput(dp);
    goto bad;
  }
  // 아이노드 번호는 장치 안에서만 의미가 있으므로
  // 장치를 가로질러 연결할 수 없다.
  if (dp->dev != ip->dev || dirlink(dp, name, ip->inum) < 0) {
    iunlockput(dp);
    goto bad;
  }
  iunlockput(dp);
  iput(ip);

  end_op();

  return 0;

bad:
  // 새 항목을 만들지 못했으므로 미리 늘린 링크 수를 되돌린다.
  ilock(ip);
  ip->nlink--;
  iupdate(ip);
  iunlockput(ip);
  end_op();
  return -1;
}

// 자신과 부모를 가리키는 첫 두 항목을 제외하고
// 사용 중인 이름이 있는지 검사한다.
static int
isdirempty(struct inode *dp)
{
  int off;
  struct dirent de;

  for (off = 2 * sizeof(de); off < dp->size; off += sizeof(de)) {
    if (readi(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
      panic("isdirempty: readi");
    if (de.inum != 0)
      return 0;
  }
  return 1;
}

// 디렉터리에서 이름 하나를 지운다.
// 마지막 링크와 메모리 참조가 모두 사라져야 데이터가 해제된다.
uint64
sys_unlink(void)
{
  struct inode *ip, *dp;
  struct dirent de;
  char name[DIRSIZ], path[MAXPATH];
  uint off;

  if (argstr(0, path, MAXPATH) < 0)
    return -1;

  begin_op();
  if ((dp = nameiparent(path, name)) == 0) {
    end_op();
    return -1;
  }

  ilock(dp);

  // 디렉터리 구조를 유지하려면 자신(.)과 부모(..) 항목은 지우면 안 된다.
  if (namecmp(name, ".") == 0 || namecmp(name, "..") == 0)
    goto bad;

  if ((ip = dirlookup(dp, name, &off)) == 0)
    goto bad;
  ilock(ip);

  if (ip->nlink < 1)
    panic("unlink: nlink < 1");
  if (ip->type == T_DIR && !isdirempty(ip)) {
    iunlockput(ip);
    goto bad;
  }

  // 항목을 0으로 덮어 다음 dirlink()에서 이 자리를 재사용할 수 있게 한다.
  memset(&de, 0, sizeof(de));
  if (writei(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
    panic("unlink: writei");
  if (ip->type == T_DIR) {
    // 삭제한 하위 디렉터리의 .. 항목이 부모를 가리키던 링크도 사라진다.
    dp->nlink--;
    iupdate(dp);
  }
  iunlockput(dp);

  ip->nlink--;
  iupdate(ip);
  iunlockput(ip);

  end_op();

  return 0;

bad:
  iunlockput(dp);
  end_op();
  return -1;
}

// 새 항목을 만들고 잠긴 아이노드를 반환한다.
// open, mkdir, mknod가 공통으로 쓴다.
static struct inode *
create(char *path, short type, short major, short minor)
{
  struct inode *ip, *dp;
  char name[DIRSIZ];

  if ((dp = nameiparent(path, name)) == 0)
    return 0;

  ilock(dp);

  if (dp->nlink == 0) {
    iunlockput(dp);
    return 0;
  }

  // 새 디렉터리의 .. 항목을 추가할 때 부모의 링크 수가 넘치지 않아야 한다.
  if (type == T_DIR && dp->nlink >= NLINK_MAX) {
    iunlockput(dp);
    return 0;
  }

  // O_CREATE로 일반 파일을 열 때는 같은 이름의 기존 파일이나 장치도 허용한다.
  if ((ip = dirlookup(dp, name, 0)) != 0) {
    iunlockput(dp);
    ilock(ip);
    if (type == T_FILE && (ip->type == T_FILE || ip->type == T_DEVICE))
      return ip;
    iunlockput(ip);
    return 0;
  }

  if ((ip = ialloc(dp->dev, type)) == 0) {
    iunlockput(dp);
    return 0;
  }

  ilock(ip);
  ip->major = major;
  ip->minor = minor;
  ip->nlink = 1;
  iupdate(ip);

  if (type == T_DIR) { // 자신과 부모를 가리키는 항목을 만든다.
    // 자신의 링크 수에 점(.)까지 세면 마지막 이름을 지워도 0이 되지 않는다.
    if (dirlink(ip, ".", ip->inum) < 0 || dirlink(ip, "..", dp->inum) < 0)
      goto fail;
  }

  if (dirlink(dp, name, ip->inum) < 0)
    goto fail;

  if (type == T_DIR) {
    // 부모에 새 이름을 등록한 뒤에야 생성이 확정된다.
    dp->nlink++; // 새 .. 항목이 부모를 가리킨다.
    iupdate(dp);
  }

  iunlockput(dp);

  return ip;

fail:
  // 링크 수를 0으로 만들어 마지막 iput()에서 미완성 아이노드까지 회수한다.
  ip->nlink = 0;
  iupdate(ip);
  iunlockput(ip);
  iunlockput(dp);
  return 0;
}

// 경로를 열어 아이노드 → 열린 파일 → 프로세스의 파일 디스크립터를 연결한다.
uint64
sys_open(void)
{
  char path[MAXPATH];
  int fd, omode;
  struct file *f;
  struct inode *ip;
  int n;

  argint(1, &omode);
  if ((n = argstr(0, path, MAXPATH)) < 0)
    return -1;

  begin_op();

  if (omode & O_CREATE) {
    ip = create(path, T_FILE, 0, 0);
    if (ip == 0) {
      end_op();
      return -1;
    }
  } else {
    if ((ip = namei(path)) == 0) {
      end_op();
      return -1;
    }
    ilock(ip);
    if (ip->type == T_DIR && omode != O_RDONLY) {
      iunlockput(ip);
      end_op();
      return -1;
    }
  }

  if (ip->type == T_DEVICE && (ip->major < 0 || ip->major >= NDEV)) {
    iunlockput(ip);
    end_op();
    return -1;
  }

  // 시스템 전체의 파일 칸과 현재 프로세스의 디스크립터가 모두 필요하다.
  if ((f = filealloc()) == 0 || (fd = fdalloc(f)) < 0) {
    if (f)
      fileclose(f);
    iunlockput(ip);
    end_op();
    return -1;
  }

  if (ip->type == T_DEVICE) {
    f->type = FD_DEVICE;
    f->major = ip->major;
  } else {
    f->type = FD_INODE;
    f->off = 0;
  }
  f->ip = ip;
  f->readable = !(omode & O_WRONLY);
  f->writable = (omode & O_WRONLY) || (omode & O_RDWR);

  // 두 자원을 확보한 뒤에만 기존 내용을 지운다.
  if ((omode & O_TRUNC) && ip->type == T_FILE) {
    itrunc(ip);
  }

  iunlock(ip);
  end_op();

  return fd;
}

// 디렉터리를 만들고 임시 참조를 놓는다. 디스크립터는 열지 않는다.
uint64
sys_mkdir(void)
{
  char path[MAXPATH];
  struct inode *ip;

  begin_op();
  if (argstr(0, path, MAXPATH) < 0 || (ip = create(path, T_DIR, 0, 0)) == 0) {
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

// 장치 종류와 장치 번호를 아이노드에 기록해 경로로 장치를 열 수 있게 한다.
uint64
sys_mknod(void)
{
  struct inode *ip;
  char path[MAXPATH];
  int major, minor;

  begin_op();
  argint(1, &major);
  argint(2, &minor);
  if ((argstr(0, path, MAXPATH)) < 0 ||
      (ip = create(path, T_DEVICE, major, minor)) == 0) {
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

// 새 경로가 디렉터리임을 먼저 확인하고 기존 작업 디렉터리의 참조를 교체한다.
uint64
sys_chdir(void)
{
  char path[MAXPATH];
  struct inode *ip;
  struct proc *p = myproc();

  begin_op();
  if (argstr(0, path, MAXPATH) < 0 || (ip = namei(path)) == 0) {
    end_op();
    return -1;
  }
  ilock(ip);
  if (ip->type != T_DIR) {
    iunlockput(ip);
    end_op();
    return -1;
  }
  iunlock(ip);
  iput(p->cwd);
  end_op();
  p->cwd = ip;
  return 0;
}

// 주소 공간을 교체하기 전에 경로와 인자를 모두 커널 메모리에 복사한다.
uint64
sys_exec(void)
{
  char path[MAXPATH], *argv[MAXARG];
  int i;
  uint64 uargv, uarg;

  argaddr(1, &uargv);
  if (argstr(0, path, MAXPATH) < 0) {
    return -1;
  }
  memset(argv, 0, sizeof(argv));
  for (i = 0;; i++) {
    if (i >= NELEM(argv)) {
      goto bad;
    }
    // argv 자체는 포인터 배열이다. 각 원소의 주소를 읽은 뒤
    // 그 주소의 문자열을 따로 복사한다.
    if (fetchaddr(uargv + sizeof(uint64) * i, (uint64 *)&uarg) < 0) {
      goto bad;
    }
    if (uarg == 0) {
      argv[i] = 0;
      break;
    }
    argv[i] = kalloc();
    if (argv[i] == 0)
      goto bad;
    if (fetchstr(uarg, argv[i], PGSIZE) < 0)
      goto bad;
  }

  int ret = kexec(path, argv);

  // 성공하면 문자열이 새 사용자 스택에 있으므로 커널의 임시
  // 사본은 양쪽 경로 모두에서 해제한다.
  for (i = 0; i < NELEM(argv) && argv[i] != 0; i++)
    kfree(argv[i]);

  return ret;

bad:
  for (i = 0; i < NELEM(argv) && argv[i] != 0; i++)
    kfree(argv[i]);
  return -1;
}

// 읽기 끝과 쓰기 끝을 만든 뒤 두 번호를 사용자 배열에 돌려준다.
uint64
sys_pipe(void)
{
  uint64 fdarray; // 정수 두 개를 받을 사용자 주소
  struct file *rf, *wf;
  int fd0, fd1;
  struct proc *p = myproc();

  argaddr(0, &fdarray);
  if (pipealloc(&rf, &wf) < 0)
    return -1;
  fd0 = -1;
  if ((fd0 = fdalloc(rf)) < 0 || (fd1 = fdalloc(wf)) < 0) {
    if (fd0 >= 0)
      p->ofile[fd0] = 0;
    fileclose(rf);
    fileclose(wf);
    return -1;
  }
  if (copyout(p->pagetable, p->sz, fdarray, (char *)&fd0, sizeof(fd0)) < 0 ||
      copyout(p->pagetable, p->sz, fdarray + sizeof(fd0), (char *)&fd1,
              sizeof(fd1)) < 0) {
    // 번호를 전달하지 못했으므로 디스크립터와 양쪽 파일 참조를 모두 회수한다.
    p->ofile[fd0] = 0;
    p->ofile[fd1] = 0;
    fileclose(rf);
    fileclose(wf);
    return -1;
  }
  return 0;
}
