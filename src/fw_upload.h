// fw_upload.h — "Update from file": the gauge makes its own WiFi network and takes a
// signed release file (.gfw) from a browser. For a vehicle with no WiFi in reach.
//
// Only files signed with the project's release key are accepted, the same key that
// protects "Check update". Unlike that one, it also takes an OLDER release: someone
// standing at the gauge chose the file, and it is a way back from a bad version.
//
// Blocking, on core 1, with OBD and Bluetooth stopped; the caller restarts after.
// The file goes to the spare firmware slot and is only selected once its signature
// checks out. If the new version does not run for 20 s, the bootloader returns to
// the old one (see verifyRollbackLater() in main.cpp).
#pragma once
void fwUploadRun(void (*pump)(const char* status));
