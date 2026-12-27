#pragma once
#include <stddef.h>
#include <stdint.h>
#include "board_caps.h"
#include "solar.h"

// ota_update.h — menu-triggered firmware update ("Check update").
//
// Joins the first stored+visible WiFi network (wifi_cred_store), fetches
// manifest.txt (and manifest.sig) from the GitHub Pages release channel over
// HTTPS, and — if the release version differs from the running FW_VERSION —
// streams the bin into the spare OTA slot with a running SHA-256, verifying
// against the manifest hash BEFORE the slot is activated. Reboots itself on
// success; on any failure it shows the reason via pump() and returns
// (running slot untouched — the caller reboots to restore normal operation).
//
// TLS note: the fetch validates the server certificate chain against the
// Mozilla root-CA bundle embedded in the IDF libs (setCACertBundle). The
// manifest signature stays the primary integrity/authenticity control; TLS
// validation is defense in depth against an on-path attacker.
//
// Manifest authenticity: the manifest must carry a valid ECDSA-P256/SHA-256
// signature (manifest.sig) verifying against ota_pubkey.h's compiled-in
// OTA_PUBKEY_PEM, or the update is refused outright. A real key is mandatory
// (build-time assert in ota_update.cpp) — there is no unsigned fallback.
void otaCheckUpdate(void (*pump)(const char* status), const GeoLocation& geo);

// Is this a signature by the project's release key (ota_pubkey.h) over a SHA-256?
bool releaseSignatureOk(const uint8_t hash[32], const uint8_t* sig, size_t len);

// Shared with the camera list update (gps/camera_update.cpp).
void say(void (*pump)(const char*), const char* msg, uint32_t holdMs = 4000);   // show and hold
bool joinKnownWifi(void (*pump)(const char*), char* ssidOut, size_t ssidN);     // first saved network in range
