#!/usr/bin/env python3

# QEMU의 표준 입출력을 xv6 콘솔에 연결해 부팅과 셸 명령 입력을 자동화한다.
#   ./test-xv6.py usertests     전체 사용자 검사
#   ./test-xv6.py -q usertests  빠른 검사만 실행
#   ./test-xv6.py crash         로그와 고립된 아이노드의 복구 검사
#   ./test-xv6.py log           로그 복구만 검사

import argparse, os, inspect, re, signal, subprocess, sys, time
from subprocess import run

sys.stdout.reconfigure(line_buffering=True)

parser = argparse.ArgumentParser()
parser.add_argument('testrex', help="test name or regular expression")
parser.add_argument("-q", action='store_true', help="usertests quick")
args = parser.parse_args()

# 실행 중인 make qemu 프로세스와 그동안 수신한 콘솔 출력을 함께 관리한다.
class QEMU(object):

    # 처음 시작할 때는 새 이미지를 만들고, 장애 복구를
    # 확인할 때는 기존 파일을 그대로 부팅한다.
    def __init__(self, reset=False):
        if reset:
            self.build_xv6()
            self.reset_fs()
        q = ["make", "qemu"]
        self.proc = subprocess.Popen(q, stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE,
                                      stderr=subprocess.STDOUT)
        os.set_blocking(self.proc.stdout.fileno(), False)
        self.output = ""
        self.outbytes = bytearray()
        self.reported = 0
        time.sleep(1)

    # 이전 검사가 바꾼 디스크를 지우고 초기 사용자
    # 프로그램이 든 fs.img를 다시 만든다.
    def reset_fs(self):
        try:
            run(["rm", "-f", "fs.img"], check=True)
            run(["make", "fs.img"], check=True)
        except subprocess.CalledProcessError as e:
            print(f"Command failed with exit code {e.returncode}")

    # 실행 전에 커널과 의존 파일을 최신 상태로 빌드한다.
    def build_xv6(self):
        try:
            run(["make", "kernel/kernel"], check=True)
        except subprocess.CalledProcessError as e:
            print(f"Command failed with exit code {e.returncode}")

    # 실패 시 그때까지 모은 출력 전체를 파일로 남긴다.
    def save_output(self):
      try:
        with open("test-xv6.out", "w") as f:
            f.write(self.output)
            f.close()
      except OSError as e:
        print("Provided a bad results path. Error:", e)     
        
    # 입력을 바이트로 변환하고 즉시 비워 셸에 전달한다.
    # 줄바꿈은 호출자가 넣는다.
    def cmd(self, c):
        if isinstance(c, str):
            c = c.encode('utf-8')
        self.proc.stdin.write(c)
        self.proc.stdin.flush()
        
    # make의 자식인 QEMU를 강제 종료해 xv6가 정리 작업을
    # 하지 못한 장애 상황을 만든다.
    def crash(self):
        ps = run(['ps', '-opid', '--no-headers', '--ppid', str(self.proc.pid)], stdout=subprocess.PIPE, encoding='utf8')
        kids = [int(line) for line in ps.stdout.splitlines()]
        if len(kids) == 0:
            print("no qemu")
            sys.exit(1)
        print("kill", kids[0])
        os.kill(kids[0], signal.SIGKILL)

    # 테스트를 시작할 때 실행한 make 프로세스에 종료를 요청한다.
    def stop(self):
        self.proc.terminate()

    # 읽을 수 있는 데이터만 가져온다.
    # 여러 번에 나뉜 UTF-8 문자를 위해 바이트를 먼저 모은다.
    def read(self):
        while True:
            try:
                buf = os.read(self.proc.stdout.fileno(), 4096)
            except BlockingIOError:
                break
            if len(buf) == 0:  # 출력 파이프가 닫혔다.
                break
            self.outbytes.extend(buf)
        self.output = self.outbytes.decode("utf-8", "replace")

    # 누적한 콘솔 출력을 줄 단위로 나눈다.
    def lines(self):
        return self.output.splitlines()

    # 기대한 출력을 찾지 못하면 로그를 보존한 뒤 실패로 종료한다.
    def error(self, *regexps):
        print("FAIL: match failed", regexps)
        self.save_output()
        self.stop()
        sys.exit(1)

    # 각 줄의 시작에서 주어진 패턴 중 하나가 맞는지 검사한다.
    # 대기 중에는 불일치도 허용한다.
    def match(self, *regexps, exit=True):
        found = False
        for line in self.lines():
            if any(re.match(r, line) for r in regexps):
                print(line)
                found = True
        if not found and exit:
            self.error(*regexps)
        return found

    # 마지막으로 보고한 위치 이후의 완성된 줄만 한 번씩 출력한다.
    # 줄바꿈이 아직 도착하지 않은 마지막 조각은 다음 호출에서 처리한다.
    def progress(self, regexp):
        end = self.output.rfind("\n") + 1
        if end <= self.reported:
            return
        for line in self.output[self.reported:end].splitlines():
            if re.match(regexp, line):
                print(line)
        self.reported = end

    # 제한 시간까지 출력을 주기적으로 읽어 진행 상황을
    # 보여 주고 종료 패턴을 찾는다.
    def monitor(self, *regexps, progress="", timeout):
        deadline = time.time() + timeout
        while True:
            time.sleep(1)
            timeleft = deadline - time.time()
            if timeleft < 0:
                self.error(*regexps)
            self.read()
            if progress:
                self.progress(progress)
            if self.match(*regexps, exit=False):
                return

# 여러 파일에 동시에 쓰는 도중 가상 머신을 멈춰 로그
# 복구가 필요한 상황을 유도한다.
def crash_log():
    q = QEMU(True)
    q.cmd("logstress f0 f1 f2 f3 f4 f5\n")
    time.sleep(2)
    q.crash()
    q.stop()

# 같은 이미지로 재부팅한다. 복구가 실제로 일어났다면 디렉터리에서 f5도 확인한다.
def recover_log():
    q = QEMU()
    time.sleep(2)
    q.read()
    ok = q.match('^recovering', exit=False)
    if ok:
        q.cmd("ls\n")
        q.monitor('f5', timeout=30)
    q.stop()
    return ok

# 열린 파일의 이름만 제거한 상태에서 멈춰 디스크에 링크 없는 파일을 남긴다.
def forphan():
    q = QEMU(True)
    q.cmd("forphan\n")
    q.monitor('wait', timeout=30)
    q.crash()
    q.stop()

# 작업 디렉터리의 이름을 제거한 상태에서 멈춰 디렉터리 회수 경로를 검사한다.
def dorphan():
    q = QEMU(True)
    q.cmd("dorphan\n")
    q.monitor('wait', timeout=30)
    q.crash()
    q.stop()

# 부팅 중 커널의 ireclaim이 고립된 아이노드를 찾아 출력하는지 확인한다.
def recover_orphan():
    q = QEMU()
    q.monitor('^ireclaim', timeout=30)
    q.stop()

# 중단 시점에 따라 재실행할 로그가 없을 수 있으므로 최대 20번 시도한다.
def test_log():
    print("Test recovery of log")
    for i in range(20):
        crash_log()
        ok = recover_log()
        if ok:
            print("OK")
            return
        print("log attempt ", i+1)
    print("FAIL")
    sys.exit(1)
    
# 일반 파일의 마지막 참조가 강제 종료로 사라진 경우를 검사한다.
def test_forphan():
    print("Test recovery of an orphaned file")
    forphan()
    recover_orphan()
    print("OK")

# 작업 디렉터리 참조가 강제 종료로 사라진 경우를 검사한다.
def test_dorphan():
    print("Test recovery of an orphaned file")
    dorphan()
    recover_orphan()
    print("OK")

# 독립적인 세 가지 장애 시나리오를 순서대로 실행한다.
def test_crash():
    test_log()
    test_forphan()
    test_dorphan()

# 전체, 빠른 검사, 개별 검사 중 하나를 실행하고
# 최종 성공 문구가 나올 때까지 기다린다.
def test_usertests(test=""):
    timeout = 600
    opt = ""
    if args.q:
        opt = " -q"
        timeout = 300
    elif test != "":
        opt += " " + test
    q = QEMU(True)
    q.cmd("usertests" + opt + "\n")
    q.monitor('^ALL TESTS PASSED', progress='test', timeout=timeout)
    q.stop()

# 명령줄 정규식에 맞는 test 함수들을 실행한다. 일치하는 함수가 없으면
# 입력값을 xv6 내부의 개별 usertests 검사 이름으로 사용한다.
def main():
    print(args)
    rex = r'%s' % args.testrex
    funcs = [(obj,name) for name,obj in inspect.getmembers(sys.modules[__name__]) 
                     if (inspect.isfunction(obj) and 
                         name.startswith('test'))]
    none = True
    for (f,n) in funcs:
        if re.search(rex, n):
            none = False
            f()
    if none:
        test_usertests(test=args.testrex)

main()
