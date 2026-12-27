#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <windows.h>
#include <setjmp.h>
static __thread int tls = 41;
static jmp_buf jb;
int main(int argc, char** argv) {
  SYSTEM_INFO si; GetSystemInfo(&si); volatile double x = 2; char b[64];
  printf("argc=%d argv1=%s sqrt=%.6f page=%lu tid=%lu\n", argc, argc > 1 ? argv[1] : "-", sqrt(x), si.dwPageSize, GetCurrentThreadId());
  tls++; volatile int n = 0; int r = setjmp(jb); if (!r) { n = 7; longjmp(jb, 5); }
  int k = snprintf(b, 8, "%s", "truncated-text"); volatile char big[70000]; big[69999] = 1; 
  printf("tls=%d setjmp=%d n=%d snprintf=%d '%s' chkstk=%d\n", tls, r, n, k, b, big[69999]);
  return strcmp(b, "truncat") ? 1 : 0;
}
