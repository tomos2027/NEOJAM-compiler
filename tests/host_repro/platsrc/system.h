// Copyright 2014-2024 the IchigoJam authors. All rights reserved. MIT license.

#include <unistd.h>

void system_init();
void enterDeepSleep(int waitsec);
INLINE void deepPowerDown();
INLINE void IJB_sleep();
S_INLINE void IJB_reset();

int getSleepFlag() {
  return 0;
}
void system_init() {
}
void enterDeepSleep(int waitsec) {
}
INLINE void deepPowerDown() {
}
INLINE void IJB_sleep() {
}
S_INLINE void IJB_reset() {
}
int IJB_wait(int n, int active) { // if stop ret 1
#ifndef __CPM__
  usleep(n * 1000000 / 60);
#endif
  if (getenv("SNAP")) { // WAIT毎にVRAMをstderrへダンプ (アニメーション比較用)
    static long wcnt;
    wcnt++;
    long lim = atol(getenv("SNAP"));
    if (lim > 0 && wcnt <= lim) {
      fprintf(stderr, "[W%ld]", wcnt);
      for (int y = 0; y < 24; y++) {
        fprintf(stderr, "|");
        for (int x = 0; x < 32; x++) {
          int c = ram[OFFSET_RAM_VRAM + y * 32 + x];
          fputc(c >= 32 && c < 127 ? c : (c == 1 ? '*' : (c ? '#' : '.')), stderr);
        }
      }
      fprintf(stderr, "\n");
    }
  }
  return 0;
}

void ichigojam_main(void);

int main() {
  ichigojam_main();
  return 0;
}
