// g9daemon: keeps the Samsung Odyssey G9 (SAM 773C) at native 5120x1440 @ 60 Hz on Apple Silicon.
// - Applies an EDID override (Apple private IOAVServiceSetVirtualEDIDMode, mode 1) when it is missing.
// - Switches the G9 to the 5120x1440 @ 60 Hz 1.0x mode after the override is applied or the G9 (re)connects.
// Kill switch: create ~/Projects/g9edid/DISABLED and the daemon does nothing.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <stdarg.h>
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#include <ApplicationServices/ApplicationServices.h>

typedef CFTypeRef IOAVServiceRef;
extern IOAVServiceRef IOAVServiceCreateWithService(CFAllocatorRef, io_service_t);
extern IOReturn IOAVServiceCopyEDID(IOAVServiceRef, CFDataRef *);
extern IOReturn IOAVServiceSetVirtualEDIDMode(IOAVServiceRef, uint32_t, CFDataRef);

typedef struct { uint32_t modeNumber, flags, width, height, depth; uint8_t unk[170]; uint16_t freq; uint8_t more[16]; float density; } CGSMode;
extern void CGSGetNumberOfDisplayModes(CGDirectDisplayID, int *);
extern void CGSGetDisplayModeDescriptionOfLength(CGDirectDisplayID, int, CGSMode *, int);
extern void CGSGetCurrentDisplayMode(CGDirectDisplayID, int *);
extern CGError CGSConfigureDisplayMode(CGDisplayConfigRef, CGDirectDisplayID, int);

static char edidPath[1024], disabledPath[1024];
static CFDataRef overrideEDID;
static CFRunLoopTimerRef pending;
static int wantMode;        // 1 = switch the G9 to 5120x1440 on the next check
static time_t lastApply;

static void logf_(const char *fmt, ...) {
    time_t t = time(NULL); char ts[32]; strftime(ts, sizeof ts, "%F %T", localtime(&t));
    va_list ap; va_start(ap, fmt); printf("%s ", ts); vprintf(fmt, ap); printf("\n"); va_end(ap); fflush(stdout);
}

static IOAVServiceRef findG9(int *overrideActive) {
    io_iterator_t it; IOAVServiceRef found = NULL;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("DCPAVServiceProxy"), &it)) return NULL;
    io_service_t s;
    while ((s = IOIteratorNext(it))) {
        CFStringRef loc = IORegistryEntryCreateCFProperty(s, CFSTR("Location"), NULL, 0);
        int ext = loc && CFEqual(loc, CFSTR("External")); if (loc) CFRelease(loc);
        if (ext && !found) {
            IOAVServiceRef av = IOAVServiceCreateWithService(kCFAllocatorDefault, s); CFDataRef e = NULL;
            if (av && IOAVServiceCopyEDID(av, &e) == kIOReturnSuccess && e) {
                const uint8_t *b = CFDataGetBytePtr(e); CFIndex n = CFDataGetLength(e);
                if (n >= 384 && b[8] == 0x4c && b[9] == 0x2d && b[10] == 0x3c && b[11] == 0x77) {
                    *overrideActive = (b[126] == 2 && b[256] == 0x70);
                    found = av; av = NULL;
                }
                CFRelease(e);
            }
            if (av) CFRelease(av);
        }
        IOObjectRelease(s);
    }
    IOObjectRelease(it);
    return found;
}

static CGDirectDisplayID findG9Display(void) {
    uint32_t n; CGDirectDisplayID ids[16];
    if (CGGetOnlineDisplayList(16, ids, &n)) return 0;
    for (uint32_t i = 0; i < n; i++)
        if (CGDisplayVendorNumber(ids[i]) == 0x4c2d && CGDisplayModelNumber(ids[i]) == 0x773c) return ids[i];
    return 0;
}

static void schedule(double seconds);

static void check(void) {
    if (access(disabledPath, F_OK) == 0) return;
    int active = 0; IOAVServiceRef g9 = findG9(&active);
    if (!g9) return;
    if (!active) {
        if (time(NULL) - lastApply < 20) { CFRelease(g9); schedule(10); return; }  // don't hammer the link
        IOReturn r = IOAVServiceSetVirtualEDIDMode(g9, 1, overrideEDID);
        lastApply = time(NULL);
        logf_("override missing, applied: 0x%x", r);
        CFRelease(g9); wantMode = 1; schedule(10); return;
    }
    CFRelease(g9);
    if (!wantMode) return;
    CGDirectDisplayID d = findG9Display();
    if (!d) { schedule(5); return; }
    int count = 0, cur = -1, target = -1; CGSGetNumberOfDisplayModes(d, &count); CGSGetCurrentDisplayMode(d, &cur);
    for (int i = 0; i < count; i++) {
        CGSMode m; memset(&m, 0, sizeof m); CGSGetDisplayModeDescriptionOfLength(d, i, &m, sizeof m);
        if (m.width == 5120 && m.height == 1440 && m.freq == 60 && m.density == 1.0f) { target = i; break; }
    }
    if (target < 0) { logf_("5120x1440 mode not listed yet"); schedule(5); return; }
    wantMode = 0;
    if (cur == target) { logf_("G9 already at 5120x1440 @ 60"); return; }
    CGDisplayConfigRef c; CGBeginDisplayConfiguration(&c);
    CGError e = CGSConfigureDisplayMode(c, d, target);
    CGError f = CGCompleteDisplayConfiguration(c, kCGConfigurePermanently);
    logf_("switched G9 from mode %d to %d (5120x1440 @ 60): %d/%d", cur, target, e, f);
}

static void timerFired(CFRunLoopTimerRef t, void *info) { pending = NULL; check(); }
static void schedule(double seconds) {
    if (pending) { CFRunLoopTimerInvalidate(pending); CFRelease(pending); }
    pending = CFRunLoopTimerCreate(NULL, CFAbsoluteTimeGetCurrent() + seconds, 0, 0, 0, timerFired, NULL);
    CFRunLoopAddTimer(CFRunLoopGetMain(), pending, kCFRunLoopCommonModes);
}
static void poll(CFRunLoopTimerRef t, void *info) { if (!pending) check(); }

static void reconfig(CGDirectDisplayID d, CGDisplayChangeSummaryFlags flags, void *info) {
    if (flags & kCGDisplayBeginConfigurationFlag) return;
    if (CGDisplayVendorNumber(d) == 0x4c2d && CGDisplayModelNumber(d) == 0x773c && (flags & kCGDisplayAddFlag)) {
        logf_("G9 connected"); wantMode = 1;
    }
    schedule(3);
}

int main(int argc, char **argv) {
    const char *home = getenv("HOME");
    snprintf(edidPath, sizeof edidPath, "%s/Projects/g9edid/g9-5120x1440-RB-60Hz.bin", home);
    snprintf(disabledPath, sizeof disabledPath, "%s/Projects/g9edid/DISABLED", home);
    FILE *fp = fopen(edidPath, "rb"); if (!fp) { perror(edidPath); return 1; }
    uint8_t buf[1024]; size_t n = fread(buf, 1, sizeof buf, fp); fclose(fp);
    if (n != 384) { logf_("unexpected EDID size %zu", n); return 1; }
    overrideEDID = CFDataCreate(NULL, buf, (CFIndex)n);
    logf_("g9daemon started");
    wantMode = 1;
    CGDisplayRegisterReconfigurationCallback(reconfig, NULL);
    CFRunLoopTimerRef p = CFRunLoopTimerCreate(NULL, CFAbsoluteTimeGetCurrent() + 10, 10, 0, 0, poll, NULL);
    CFRunLoopAddTimer(CFRunLoopGetMain(), p, kCFRunLoopCommonModes);
    schedule(1);
    CFRunLoopRun();
    return 0;
}
