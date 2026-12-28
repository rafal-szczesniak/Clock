#include "ScheduleManager.h"

#include "../Sensor/SensorManager.h"
#include "../Storage/StorageManager.h"
#include "../Time/TimeManager.h"
#include "../Statistics/StatisticsManager.h"
#include "../Display/DisplayManager.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

// ==========================================
// USTAWIENIA - zgodne z WeatherStation(9)
// ==========================================

static const unsigned long MEASUREMENT_INTERVAL_MS =
    300000UL; // 5 minut

// ==========================================
// STANY HARMONOGRAMU
// ==========================================

enum ScheduleState {
    SCHEDULE_IDLE,
    SCHEDULE_MEASUREMENT,
    SCHEDULE_SAVE_DATA,
    SCHEDULE_UPDATE_STATISTICS,
    SCHEDULE_UPDATE_DISPLAY
};

static ScheduleState currentState = SCHEDULE_IDLE;

static unsigned long lastMeasurementTime = 0;
static bool firstMeasurementPending = true;

static float measuredTemperature = 0.0f;
static float measuredHumidity = 0.0f;

// ==========================================
// AKTUALIZACJA HISTORII W PAMIECI
// ==========================================

static void updateWeatherHistory(
    WeatherData &data,
    float temperature,
    float humidity,
    int64_t timestamp
) {

    int count = data.historyCount;

    if (count < 0) count = 0;
    if (count > MAX_HISTORY_COUNT) count = MAX_HISTORY_COUNT;

    if (count >= MAX_HISTORY_COUNT) {

        memmove(
            data.tempHistory,
            data.tempHistory + 1,
            sizeof(float) * (MAX_HISTORY_COUNT - 1)
        );

        memmove(
            data.humHistory,
            data.humHistory + 1,
            sizeof(float) * (MAX_HISTORY_COUNT - 1)
        );

        memmove(
            data.historyTimestamp,
            data.historyTimestamp + 1,
            sizeof(int64_t) * (MAX_HISTORY_COUNT - 1)
        );

        count = MAX_HISTORY_COUNT - 1;
    }

    data.tempHistory[count] = temperature;
    data.humHistory[count] = humidity;
    data.historyTimestamp[count] = timestamp;

    data.historyCount = count + 1;

    data.temperature = temperature;
    data.humidity = humidity;
    data.measurementValid = true;
}

// ==========================================
// AKTUALIZACJA CZASU OSTATNIEGO POMIARU
// ==========================================

static void updateLastMeasurementTime(
    WeatherData &data,
    const RtcDateTime &dateTime
) {

    snprintf(
        data.lastUpdate,
        sizeof(data.lastUpdate),
        "%02u:%02u",
        (unsigned)dateTime.hour,
        (unsigned)dateTime.minute
    );
}

// ==========================================
// INICJALIZACJA
// ==========================================

void initScheduleManager() {

    currentState = SCHEDULE_IDLE;
    lastMeasurementTime = millis();
    firstMeasurementPending = true;

    Serial.println("ScheduleManager - gotowy");
    Serial.println("ScheduleManager - pomiary co 5 minut");
}

// ==========================================
// OBSLUGA HARMONOGRAMU
// ==========================================

void handleScheduleManager(
    Inkplate &display,
    WeatherData &data
) {

    unsigned long currentTime = millis();

    // SensorManager musi byc obslugiwany w kazdej iteracji loop().
    handleSensorManager();

    switch (currentState) {

        // ----------------------------------
        // OCZEKIWANIE NA KOLEJNY POMIAR
        // ----------------------------------

        case SCHEDULE_IDLE:

            if (firstMeasurementPending ||
                currentTime - lastMeasurementTime >=
                MEASUREMENT_INTERVAL_MS) {

                firstMeasurementPending = false;
                lastMeasurementTime = currentTime;

                if (startMeasurement()) {

                    currentState = SCHEDULE_MEASUREMENT;
                    Serial.println("ScheduleManager - start serii pomiarowej");

                } else {

                    Serial.println("ScheduleManager - nie mozna rozpoczac pomiaru");
                }
            }

            break;

        // ----------------------------------
        // OCZEKIWANIE NA KONIEC SERII
        // ----------------------------------

        case SCHEDULE_MEASUREMENT:

            if (isMeasurementComplete()) {

                if (!isMeasurementValid()) {

                    Serial.println("ScheduleManager - pomiar niepoprawny");
                    currentState = SCHEDULE_IDLE;
                    break;
                }

                if (!getMeasurementResult(
                    measuredTemperature,
                    measuredHumidity
                )) {

                    Serial.println("ScheduleManager - blad pobierania wyniku");
                    currentState = SCHEDULE_IDLE;
                    break;
                }

                Serial.printf(
                    "Pomiar: %.1f C, %.1f %%\n",
                    measuredTemperature,
                    measuredHumidity
                );

                currentState = SCHEDULE_SAVE_DATA;
            }

            break;

        // ----------------------------------
        // ZAPIS DO CSV
        // ----------------------------------

        case SCHEDULE_SAVE_DATA: {

            RtcDateTime dateTime;

            if (!readRtcDateTime(display, dateTime)) {

                Serial.println("ScheduleManager - blad odczytu RTC");
                currentState = SCHEDULE_IDLE;
                break;
            }

            if (!appendWeatherRecord(
                dateTime,
                measuredTemperature,
                measuredHumidity
            )) {

                Serial.println("ScheduleManager - blad zapisu CSV");
                currentState = SCHEDULE_IDLE;
                break;
            }

            uint32_t unixTimestamp = 0;

            if (!getUtcTimestamp(display, unixTimestamp)) {

                Serial.println("ScheduleManager - blad pobrania timestamp");
                currentState = SCHEDULE_IDLE;
                break;
            }

            const int64_t timestamp2000 =
                static_cast<int64_t>(unixTimestamp) - 946684800LL;

            updateWeatherHistory(
                data,
                measuredTemperature,
                measuredHumidity,
                timestamp2000
            );

            updateLastMeasurementTime(data, dateTime);

            Serial.println("ScheduleManager - zapis CSV OK");

            currentState = SCHEDULE_UPDATE_STATISTICS;

            break;
        }

        // ----------------------------------
        // PRZELICZENIE STATYSTYK 7 DNI
        // ----------------------------------

        case SCHEDULE_UPDATE_STATISTICS:

            calculateWeatherStatistics(data);

            Serial.println("ScheduleManager - statystyki zaktualizowane");

            currentState = SCHEDULE_UPDATE_DISPLAY;

            break;

        // ----------------------------------
        // AKTUALIZACJA EKRANU
        // ----------------------------------

        case SCHEDULE_UPDATE_DISPLAY: {

            setDisplayWeatherData(data);

            RtcDateTime dateTime;

            if (readRtcDateTime(display, dateTime)) {
                drawClockScreen(display, dateTime);
                Serial.println("ScheduleManager - ekran zaktualizowany");
            } else {
                Serial.println("ScheduleManager - blad RTC przy odswiezaniu");
            }

            currentState = SCHEDULE_IDLE;

            break;
        }
    }
}
