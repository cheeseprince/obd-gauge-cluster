// fw_upload.cpp — see fw_upload.h.
#include "fw_upload.h"

#include <Arduino.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_random.h>
#include <mbedtls/sha256.h>

#include "fw_git.h"
#include "fw_package.h"
#include "ota_portal.h"   // setupApSsid / setupApPass
#include "ota_update.h"   // releaseSignatureOk

namespace {

WebServer* g_srv = nullptr;
char g_token[9];                 // on our own page only: another site cannot forge an upload
FwPackage* g_pkg = nullptr;
mbedtls_sha256_context g_sha;
uint32_t g_bytes = 0;
const char* g_error = nullptr;   // first problem with the current upload
bool g_ok = false, g_done = false, g_busy = false;

void page() {
  String h = "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
             "<title>Gauge update</title><style>body{font:18px sans-serif;margin:2em;max-width:32em}"
             "input,button{font-size:18px;margin:.6em 0}</style><h2>Update from file</h2><p>Installed: ";
  h += FW_VERSION;
  h += "</p><p>Choose the <b>crowpanel_obd.gfw</b> file from the project's Releases page. Keep the gauge powered.</p>"
       "<form method=post enctype=multipart/form-data action='/fw?t=";
  h += g_token;
  h += "'><input type=file name=f required><br><button>Install</button></form>"
       "<p><a href='/exit?t=";
  h += g_token;
  h += "'>Cancel and restart the gauge</a></p>";
  g_srv->send(200, "text/html", h);
}

void fail(const char* why) {
  if (!g_error) { g_error = why; Serial.printf("[FW] %s\n", why); }
}

void onData() {
  HTTPUpload& u = g_srv->upload();
  if (u.status == UPLOAD_FILE_START) {
    g_error = nullptr;
    g_ok = false;
    g_busy = true;
    g_bytes = 0;
    delete g_pkg;
    g_pkg = new FwPackage;
    mbedtls_sha256_free(&g_sha);
    mbedtls_sha256_init(&g_sha);
    mbedtls_sha256_starts(&g_sha, 0);
    if (Update.isRunning()) Update.abort();
    if (g_srv->arg("t") != g_token) fail("Open the page again and retry.");
    else if (!Update.begin(UPDATE_SIZE_UNKNOWN)) fail("No room for the new version.");
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (g_error) return;
    g_bytes += u.currentSize;
    if (!g_pkg->feed(u.buf, u.currentSize, [](const uint8_t* d, size_t n) {
          mbedtls_sha256_update(&g_sha, d, n);
          return Update.write(const_cast<uint8_t*>(d), n) == n;
        })) fail("This is not a gauge update file, or it does not fit.");
  } else if (u.status == UPLOAD_FILE_END) {
    g_busy = false;
    const uint8_t* sig;
    size_t len;
    uint8_t hash[32];
    mbedtls_sha256_finish(&g_sha, hash);
    // Nothing is selected for start-up until this has passed.
    if (!g_error && !(g_pkg->signature(sig, len) && releaseSignatureOk(hash, sig, len)))
      fail("The file is damaged, or is not a release of this project.");
    if (!g_error && !Update.end(true)) fail("Saving failed.");
    if (g_error) Update.abort();
    else g_ok = true;
  } else {   // aborted: connection lost
    g_busy = false;
    fail("The upload was interrupted.");
    Update.abort();
  }
}

void onFinished() {
  if (g_ok) {
    g_srv->send(200, "text/html", "<h2>Installed.</h2><p>The gauge is restarting.</p>");
    g_done = true;
    return;
  }
  String h = "<h2>Not installed</h2><p>";
  h += g_error ? g_error : "No file arrived.";
  h += "</p><p>The gauge still has its old version. <a href='/'>Try again</a></p>";
  g_srv->send(200, "text/html", h);
}

}  // namespace

void fwUploadRun(void (*pump)(const char* status)) {
  snprintf(g_token, sizeof g_token, "%08lX", (unsigned long)esp_random());
  g_done = g_ok = g_busy = false;
  WiFi.persistent(false);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(setupApSsid(), setupApPass());
  WebServer srv(80);
  g_srv = &srv;
  srv.on("/", page);
  srv.on("/fw", HTTP_POST, onFinished, onData);
  srv.on("/exit", []() {
    if (g_srv->arg("t") != g_token) { page(); return; }
    g_srv->send(200, "text/html", "<p>The gauge is restarting.</p>");
    g_done = true;
  });
  srv.onNotFound(page);
  srv.begin();

  // onData() runs inside handleClient(), which does not return during an upload:
  // the screen shows a fixed notice then, not a percentage.
  char s[160];
  uint32_t last = 0;
  const uint32_t t0 = millis();
  while (!g_done && millis() - t0 < 600000) {      // 10 minutes
    srv.handleClient();
    if (millis() - last > 250) {
      last = millis();
      snprintf(s, sizeof s, "Update from file\n\nJoin WiFi: %s\nPassword: %s\nOpen http://%s\n\n%s", setupApSsid(),
               setupApPass(), WiFi.softAPIP().toString().c_str(),
               g_error ? g_error : "This screen freezes while\nthe file is sent");
      pump(s);
    }
    delay(2);
  }
  pump(g_ok ? "Installed\nrestarting..." : "Restarting...");
  delay(1000);                                     // let the browser show its page
  srv.stop();
  g_srv = nullptr;
}
