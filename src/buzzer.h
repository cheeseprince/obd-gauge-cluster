#pragma once
#include "alarm_beeper.h"   // BeepLevel, AlarmSound

// buzzer.h - the CrowPanel's on-board buzzer. alarm_beeper.h decides when it sounds; a
// 10 ms timer applies that, so saving settings or redrawing the screen cannot swallow or
// stretch a beep.
namespace buzzer {
void begin();                                       // after display::begin(); starts silent
void setAlarm(BeepLevel level, AlarmSound sound);   // what is on the screen, and the setting
void preview(AlarmSound sound);                     // plays its warning and critical patterns once
}
