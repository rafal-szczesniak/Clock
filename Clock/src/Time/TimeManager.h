#ifndef TIME_MANAGER_H
#define TIME_MANAGER_H

#include "Inkplate.h"
#include <stdint.h>

struct RtcDateTime {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    uint8_t weekday;
};

void initTimeManager(Inkplate &display);

bool readRtcDateTime(
    Inkplate &display,
    RtcDateTime &dateTime
);

bool setRtcDateTime(
    Inkplate &display,
    const RtcDateTime &dateTime
);

bool getUtcTimestamp(
    Inkplate &display,
    uint32_t &timestamp
);

void printRtcDateTime(Inkplate &display);

#endif
