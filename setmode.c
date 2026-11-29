#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <ApplicationServices/ApplicationServices.h>
extern CGError CGSConfigureDisplayMode(CGDisplayConfigRef, CGDirectDisplayID, int);
extern void CGSGetCurrentDisplayMode(CGDirectDisplayID, int*);
static CGDirectDisplayID g9(void){ uint32_t n; CGDirectDisplayID ids[16]; CGGetOnlineDisplayList(16,ids,&n);
 for(uint32_t i=0;i<n;i++) if(CGDisplayVendorNumber(ids[i])==0x4c2d) return ids[i]; return 0; }
static int set(CGDirectDisplayID d,int mode){ CGDisplayConfigRef c; CGBeginDisplayConfiguration(&c);
 CGError e=CGSConfigureDisplayMode(c,d,mode); CGError f=CGCompleteDisplayConfiguration(c,kCGConfigurePermanently);
 printf("set mode %d -> %d/%d\n",mode,e,f); fflush(stdout); return e||f; }
int main(int argc,char**argv){ int target=atoi(argv[1]), wait=atoi(argv[2]); const char*keep=argv[3];
 CGDirectDisplayID d=g9(); int old; CGSGetCurrentDisplayMode(d,&old); printf("display %u old mode %d\n",d,old);
 unlink(keep); if(set(d,target)) return 1;
 for(int s=0;s<wait;s++){ sleep(1); if(access(keep,F_OK)==0){ printf("kept\n"); return 0; } }
 d=g9(); printf("timeout, reverting\n"); return set(d,old); }
