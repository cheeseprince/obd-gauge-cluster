// Host tests for the GPS changes to existing code: places that do not observe DST,
// the Cameras page in the knob rotation, and the camera menu rows.
#include "check.h"
#include "nav_model.h"
#include "ntp_time.h"
#include "settings_menu.h"
#include "solar.h"
#include "vehicle_active.h"

extern const VehicleProfile GM_SIERRA_LZ0_PROFILE;

int main() {
  GeoLocation az;                                   // Phoenix
  az.lat = 33.45f; az.lon = -112.07f; az.tzStd = -7;
  const time_t july = 1783000000;                   // 2026-07-02 13:46:40 UTC
  CHECK(utcToLocal(july, az).h == 7);               // default: US DST, as before this change
  az.dst = false;
  CHECK(utcToLocal(july, az).h == 6);
  float rise = 0, set = 0, riseDst = 0, setDst = 0;
  CHECK(sunTimesLocal(2026, 7, 2, az, rise, set));
  az.dst = true;
  CHECK(sunTimesLocal(2026, 7, 2, az, riseDst, setDst));
  CHECK_NEAR(riseDst - rise, 1.0, 1e-3);
  CHECK_NEAR(setDst - set, 1.0, 1e-3);
  CHECK(sunTimesLocal(2026, 1, 2, az, riseDst, setDst));   // winter: the flag changes nothing
  az.dst = false;
  CHECK(sunTimesLocal(2026, 1, 2, az, rise, set));
  CHECK_NEAR(rise, riseDst, 1e-6);
  g_activeProfile = &GM_SIERRA_LZ0_PROFILE;
  {  // no GPS: the rotation is exactly what it was (last tile wraps to first)
    nav::setCamerasPage(false);
    NavState s;
    s.focus = StatId::Oil; s.quadPage = 6;
    nav::cursorNext(s);
    CHECK(s.view == View::Quad && s.focus == StatId::Trans && s.quadPage == 0);
  }
  {  // with a GPS: last tile -> Cameras -> first tile, and the same backwards
    nav::setCamerasPage(true);
    NavState s;
    s.focus = StatId::Oil; s.quadPage = 6;
    nav::cursorNext(s);
    CHECK(s.view == View::Cameras);
    nav::cursorNext(s);
    CHECK(s.view == View::Quad && s.focus == StatId::Trans && s.quadPage == 0);
    nav::cursorPrev(s);
    CHECK(s.view == View::Cameras);
    nav::cursorPrev(s);
    CHECK(s.view == View::Quad && s.focus == StatId::Oil && s.quadPage == 6);
  }
  {  // turning inside one gauge's trend view never jumps to Cameras
    NavState s;
    s.view = View::Focus; s.focus = StatId::Oil; s.quadPage = 6;
    nav::cursorNext(s);
    CHECK(s.view == View::Focus && s.focus == StatId::Trans);
  }
  {  // pressing on Cameras goes back to the tile you came from
    NavState s;
    s.view = View::Cameras; s.focus = StatId::Boost;
    nav::press(s);
    CHECK(s.view == View::Quad && s.focus == StatId::Boost && s.quadPage == nav::quadPageForStat(StatId::Boost));
  }
  {  // opened from the menu without a GPS: turning still gets you out
    nav::setCamerasPage(false);
    NavState s;
    s.view = View::Cameras;
    nav::cursorNext(s);
    CHECK(s.view == View::Quad && s.focus == StatId::Trans);
  }
  {  // the camera rows exist only once a GPS has been seen; no WiFi support hides the update
    const MenuItem cam[] = {MenuItem::Cameras, MenuItem::CameraRange, MenuItem::UpdateCameras};
    menuSetGps(false);
    for (MenuItem it : cam) CHECK(!menuItemVisible(it));
    menuSetGps(true);
    for (MenuItem it : cam) CHECK(menuItemVisible(it));
    menuSetCaps(true, true, false);
    CHECK(menuItemVisible(MenuItem::Cameras) && !menuItemVisible(MenuItem::UpdateCameras));
    menuSetCaps(true, true, true);
    MenuState m;
    menuReset(m);
    m.sel = (uint8_t)MenuItem::Cameras;
    CHECK(menuActivate(m) == MenuAction::OpenCameras);
    m.sel = (uint8_t)MenuItem::CameraRange;
    CHECK(menuActivate(m) == MenuAction::CycleCameraRange);
    m.sel = (uint8_t)MenuItem::UpdateCameras;
    CHECK(menuActivate(m) == MenuAction::UpdateCameras);
    menuSetGps(false);
  }
  {  // Closing the menu goes back to Cameras if it was opened there, otherwise to the tiles.
    NavState n;
    n.view = View::Cameras;
    nav::openMenu(n);
    CHECK(n.view == View::Menu);
    n.view = View::GpsStatus; n.view = View::Menu;   // a visit to a sub-page changes nothing
    nav::closeMenu(n);
    CHECK(n.view == View::Cameras);
    n.view = View::Quad;
    nav::openMenu(n); nav::closeMenu(n);
    CHECK(n.view == View::Quad);
    n.view = View::Focus;                            // unchanged: the trend view closes to the tiles
    nav::openMenu(n); nav::closeMenu(n);
    CHECK(n.view == View::Quad);
  }
  TEST_MAIN_END();
}
