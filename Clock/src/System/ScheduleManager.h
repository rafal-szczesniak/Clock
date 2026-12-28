#ifndef SCHEDULE_MANAGER_H
#define SCHEDULE_MANAGER_H

#include "Inkplate.h"
#include "../Config/WeatherData.h"

// Harmonogram pomiarow co 5 minut.
void initScheduleManager();

void handleScheduleManager(
    Inkplate &display,
    WeatherData &data
);

#endif
