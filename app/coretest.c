#include <stdio.h>
#include <unistd.h>
#include "g9core.h"
static void show(const char *t){ G9Status s; g9_status(&s); printf("%-22s conn=%d ovr=%d %dx%d@%.0f native=%d avail=%d\n",t,s.connected,s.overrideActive,s.width,s.height,s.refreshHz,s.atNative,s.nativeModeAvailable); }
int main(){ show("start");
 printf("set 3840x1080@120 -> %d\n", g9_set_mode(3840,1080,120)); sleep(3); show("after fallback");
 printf("set 5120x1440@60 -> %d\n", g9_set_mode(5120,1440,60)); sleep(3); show("after native");
 printf("set bogus -> %d\n", g9_set_mode(1234,567,60)); return 0; }
