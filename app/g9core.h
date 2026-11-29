// g9core: status and actions for the Samsung Odyssey G9 (SAM 773C) EDID override.
#pragma once
#include <stdint.h>

typedef struct {
    int connected;        // G9 found among external AV services
    int overrideActive;   // EDID read back has the DisplayID 5120x1440 extension
    int edidBytes;
    uint32_t displayID;   // CoreGraphics display ID, 0 if not online
    int width, height;    // current mode in pixels
    double refreshHz;
    int nativeModeAvailable;  // 5120x1440 @ 60 1.0x listed
    int atNative;             // currently in that mode
    int hdrSupported;         // SkyLight reports HDR capable
    int hdrEnabled;           // HDR toggle on in System Settings
    int linkValid;            // link data read from the G9's video interface
    int linkDepth;            // bits per component on the wire
    int linkEncoding;         // 2 = RGB, 3 = YCbCr 4:2:2 (observed values)
    int linkColorimetry;      // 7 = BT.2020 (observed)
    int linkEOTF;             // 0 = SDR, 2 = PQ (observed)
    int linkHTotal, linkVTotal;
} G9Status;

void g9_status(G9Status *out);
int g9_apply_override(const char *edidPath);   // returns IOReturn
int g9_remove_override(void);                  // returns IOReturn
int g9_set_mode(int width, int height, int hz); // returns 0 on success, -1 if mode not listed
