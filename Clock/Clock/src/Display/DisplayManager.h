
#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H

#include "Inkplate.h"
#include "../Time/TimeManager.h"
#include "../Config/WeatherData.h"

void initDisplayManager();

void setDisplayWeatherData(const WeatherData &data);
void setAnalogDisplayMode(bool enabled);
void setNetworkIconStates(bool apClientConnected, bool staConnected);

void drawClockScreen(
    Inkplate &display,
    const RtcDateTime &dateTime
);

void updateClockDisplay(
    Inkplate &display,
    const RtcDateTime &dateTime
);

void drawAnalogClockScreen(Inkplate& display, const RtcDateTime& utcDateTime, const WeatherData& data);
void updateAnalogClockScreen(Inkplate& display, const RtcDateTime& utcDateTime, const WeatherData& data);

#endif
