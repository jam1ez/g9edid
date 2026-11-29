// g9edid: minimal EDID override for one external display on Apple Silicon.
// Uses Apple's private IOKit call IOAVServiceSetVirtualEDIDMode (selector 23 on DCPAVServiceProxy).
// Usage: g9edid list | g9edid set <mode> <edid.bin> | g9edid off
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>

typedef CFTypeRef IOAVServiceRef;
extern IOAVServiceRef IOAVServiceCreateWithService(CFAllocatorRef, io_service_t);
extern IOReturn IOAVServiceCopyEDID(IOAVServiceRef, CFDataRef *);
extern IOReturn IOAVServiceSetVirtualEDIDMode(IOAVServiceRef, uint32_t mode, CFDataRef edid);

static const uint8_t VENDOR[2] = {0x4c, 0x2d};   // SAM
static const uint8_t PRODUCT[2] = {0x3c, 0x77};  // 0x773C, Odyssey G93SD

static IOAVServiceRef find_g9(int verbose) {
    io_iterator_t it; IOAVServiceRef found = NULL;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("DCPAVServiceProxy"), &it)) return NULL;
    io_service_t s;
    while ((s = IOIteratorNext(it))) {
        CFStringRef loc = IORegistryEntryCreateCFProperty(s, CFSTR("Location"), NULL, 0);
        int external = loc && CFEqual(loc, CFSTR("External"));
        if (loc) CFRelease(loc);
        if (external) {
            IOAVServiceRef av = IOAVServiceCreateWithService(kCFAllocatorDefault, s);
            CFDataRef edid = NULL;
            if (av && IOAVServiceCopyEDID(av, &edid) == kIOReturnSuccess && edid) {
                const uint8_t *b = CFDataGetBytePtr(edid); CFIndex n = CFDataGetLength(edid);
                if (verbose) printf("external service 0x%x: EDID %ld bytes, vendor %02x%02x product %02x%02x, ext count %d\n",
                                    s, (long)n, b[8], b[9], b[11], b[10], n > 126 ? b[126] : -1);
                if (n >= 128 && !memcmp(b + 8, VENDOR, 2) && !memcmp(b + 10, PRODUCT, 2) && !found) { found = av; av = NULL; }
                CFRelease(edid);
            }
            if (av) CFRelease(av);
        }
        IOObjectRelease(s);
    }
    IOObjectRelease(it);
    return found;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s list | set <mode> <edid.bin> | off\n", argv[0]); return 2; }
    IOAVServiceRef g9 = find_g9(!strcmp(argv[1], "list"));
    if (!g9) { fprintf(stderr, "G9 (SAM 773C) not found\n"); return 1; }
    if (!strcmp(argv[1], "list")) { printf("G9 found\n"); return 0; }
    uint32_t mode = 0; CFDataRef data = NULL;
    if (!strcmp(argv[1], "set") && argc == 4) {
        mode = (uint32_t)strtoul(argv[2], NULL, 0);
        FILE *f = fopen(argv[3], "rb"); if (!f) { perror(argv[3]); return 1; }
        uint8_t buf[1024]; size_t n = fread(buf, 1, sizeof buf, f); fclose(f);
        if (n < 128 || n % 128) { fprintf(stderr, "bad EDID size %zu\n", n); return 1; }
        data = CFDataCreate(NULL, buf, (CFIndex)n);
    } else if (strcmp(argv[1], "off")) { fprintf(stderr, "bad args\n"); return 2; }
    IOReturn r = IOAVServiceSetVirtualEDIDMode(g9, mode, data);
    printf("IOAVServiceSetVirtualEDIDMode(mode=%u, %ld bytes) -> 0x%x\n", mode, data ? (long)CFDataGetLength(data) : 0L, r);
    return r != kIOReturnSuccess;
}
