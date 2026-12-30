;; Emacs의 C 모드에서는 탭 대신 공백 두 칸으로 xv6 코드를 들여쓴다.
((c-mode
  (indent-tabs-mode . nil)
  (c-file-style . "bsd")
  (c-basic-offset . 2)))
