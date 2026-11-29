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
} G9Status;

void g9_status(G9Status *out);
int g9_apply_override(const char *edidPath);   // returns IOReturn
int g9_remove_override(void);                  // returns IOReturn
int g9_set_mode(int width, int height, int hz); // returns 0 on success, -1 if mode not listed
