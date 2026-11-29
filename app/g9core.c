#include "g9core.h"
#include <stdio.h>
#include <string.h>
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#include <ApplicationServices/ApplicationServices.h>
#include <dlfcn.h>

typedef CFTypeRef IOAVServiceRef;
extern IOAVServiceRef IOAVServiceCreateWithService(CFAllocatorRef, io_service_t);
extern IOReturn IOAVServiceCopyEDID(IOAVServiceRef, CFDataRef *);
extern IOReturn IOAVServiceSetVirtualEDIDMode(IOAVServiceRef, uint32_t, CFDataRef);
typedef CFTypeRef IOAVVideoInterfaceRef;
extern IOAVVideoInterfaceRef IOAVVideoInterfaceCreateWithService(CFAllocatorRef, io_service_t);
extern IOReturn IOAVVideoInterfaceGetLinkData(IOAVVideoInterfaceRef, void *);

typedef struct { uint32_t modeNumber, flags, width, height, depth; uint8_t unk[170]; uint16_t freq; uint8_t more[16]; float density; } CGSMode;
extern void CGSGetNumberOfDisplayModes(CGDirectDisplayID, int *);
extern void CGSGetDisplayModeDescriptionOfLength(CGDirectDisplayID, int, CGSMode *, int);
extern void CGSGetCurrentDisplayMode(CGDirectDisplayID, int *);
extern CGError CGSConfigureDisplayMode(CGDisplayConfigRef, CGDirectDisplayID, int);

// Name of the parent node up to the first ':', e.g. "dispext0". The AV service and the
// video interface for one display port share this prefix.
static void port_name(io_service_t s, char *out, size_t len) {
    out[0] = 0; io_registry_entry_t p;
    if (IORegistryEntryGetParentEntry(s, kIOServicePlane, &p)) return;
    io_name_t n; IORegistryEntryGetName(p, n); IOObjectRelease(p);
    char *colon = strchr(n, ':'); if (colon) *colon = 0;
    strlcpy(out, n, len);
}

static char g9_port[64];

static IOAVServiceRef find_g9(int *active, int *bytes) {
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
                if (n >= 128 && b[8] == 0x4c && b[9] == 0x2d && b[10] == 0x3c && b[11] == 0x77) {
                    if (active) *active = (n >= 384 && b[126] == 2 && b[256] == 0x70);
                    if (bytes) *bytes = (int)n;
                    port_name(s, g9_port, sizeof g9_port);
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

static CGDirectDisplayID g9_display(void) {
    uint32_t n; CGDirectDisplayID ids[16];
    if (CGGetOnlineDisplayList(16, ids, &n)) return 0;
    for (uint32_t i = 0; i < n; i++)
        if (CGDisplayVendorNumber(ids[i]) == 0x4c2d && CGDisplayModelNumber(ids[i]) == 0x773c) return ids[i];
    return 0;
}

static int find_mode(CGDirectDisplayID d, int w, int h, int hz) {
    int count = 0; CGSGetNumberOfDisplayModes(d, &count);
    for (int i = 0; i < count; i++) {
        CGSMode m; memset(&m, 0, sizeof m); CGSGetDisplayModeDescriptionOfLength(d, i, &m, sizeof m);
        if ((int)m.width == w && (int)m.height == h && m.freq == hz && m.density == 1.0f) return i;
    }
    return -1;
}

static void read_link(G9Status *out) {
    if (!g9_port[0]) return;
    io_iterator_t it;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("DCPAVVideoInterfaceProxy"), &it)) return;
    io_service_t s;
    while ((s = IOIteratorNext(it))) {
        char port[64]; port_name(s, port, sizeof port);
        if (!out->linkValid && strcmp(port, g9_port) == 0) {
            IOAVVideoInterfaceRef v = IOAVVideoInterfaceCreateWithService(kCFAllocatorDefault, s);
            uint32_t b[64]; memset(b, 0, sizeof b);
            if (v && IOAVVideoInterfaceGetLinkData(v, b) == kIOReturnSuccess && b[12] > 0) {
                out->linkValid = 1;
                out->linkDepth = (int)b[2]; out->linkEncoding = (int)b[3];
                out->linkColorimetry = (int)b[5]; out->linkEOTF = (int)b[6];
                out->linkHTotal = (int)b[11]; out->linkVTotal = (int)b[19];
            }
            if (v) CFRelease(v);
        }
        IOObjectRelease(s);
    }
    IOObjectRelease(it);
}

static void read_hdr(G9Status *out, CGDirectDisplayID d) {
    static bool (*sup)(CGDirectDisplayID), (*en)(CGDirectDisplayID);
    static int loaded;
    if (!loaded) {
        loaded = 1;
        void *h = dlopen("/System/Library/PrivateFrameworks/SkyLight.framework/SkyLight", RTLD_LAZY);
        if (h) { sup = dlsym(h, "SLSDisplaySupportsHDRMode"); en = dlsym(h, "SLSDisplayIsHDRModeEnabled"); }
    }
    if (sup) out->hdrSupported = sup(d);
    if (en) out->hdrEnabled = en(d);
}

void g9_status(G9Status *out) {
    memset(out, 0, sizeof *out);
    IOAVServiceRef av = find_g9(&out->overrideActive, &out->edidBytes);
    if (av) { out->connected = 1; CFRelease(av); read_link(out); }
    CGDirectDisplayID d = g9_display();
    out->displayID = d;
    if (!d) return;
    CGDisplayModeRef m = CGDisplayCopyDisplayMode(d);
    if (m) {
        out->width = (int)CGDisplayModeGetPixelWidth(m);
        out->height = (int)CGDisplayModeGetPixelHeight(m);
        out->refreshHz = CGDisplayModeGetRefreshRate(m);
        CGDisplayModeRelease(m);
    }
    int target = find_mode(d, 5120, 1440, 60), cur = -1;
    CGSGetCurrentDisplayMode(d, &cur);
    out->nativeModeAvailable = target >= 0;
    out->atNative = target >= 0 && cur == target;
    read_hdr(out, d);
}

int g9_apply_override(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    uint8_t buf[1024]; size_t n = fread(buf, 1, sizeof buf, f); fclose(f);
    if (n != 384) return -2;
    IOAVServiceRef av = find_g9(NULL, NULL); if (!av) return -3;
    CFDataRef data = CFDataCreate(NULL, buf, (CFIndex)n);
    IOReturn r = IOAVServiceSetVirtualEDIDMode(av, 1, data);
    CFRelease(data); CFRelease(av);
    return r;
}

int g9_remove_override(void) {
    IOAVServiceRef av = find_g9(NULL, NULL); if (!av) return -3;
    IOReturn r = IOAVServiceSetVirtualEDIDMode(av, 0, NULL);
    CFRelease(av);
    return r;
}

int g9_set_mode(int w, int h, int hz) {
    CGDirectDisplayID d = g9_display(); if (!d) return -3;
    int target = find_mode(d, w, h, hz); if (target < 0) return -1;
    CGDisplayConfigRef c; CGBeginDisplayConfiguration(&c);
    CGError e = CGSConfigureDisplayMode(c, d, target);
    CGError f = CGCompleteDisplayConfiguration(c, kCGConfigurePermanently);
    return (e || f) ? -4 : 0;
}
