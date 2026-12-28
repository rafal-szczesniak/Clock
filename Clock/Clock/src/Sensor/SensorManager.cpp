#include "SensorManager.h"

#include <Arduino.h>
#include <Adafruit_SHT4x.h>
#include <math.h>

// ==========================================
// USTAWIENIA - zgodne z WeatherStation(9)
// ==========================================

static const uint8_t MEASUREMENT_COUNT = 10;
static const unsigned long SAMPLE_INTERVAL = 1000UL;

// ==========================================
// CZUJNIK
// ==========================================

static Adafruit_SHT4x sht4 = Adafruit_SHT4x();
static bool sensorReady = false;

// ==========================================
// STAN POMIARU
// ==========================================

static bool measurementRunning = false;
static bool measurementComplete = false;
static bool measurementValid = false;

static uint8_t sampleCount = 0;
static unsigned long lastSampleTime = 0;

// ==========================================
// PRÓBKI
// ==========================================

static float temperatureSamples[MEASUREMENT_COUNT];
static float humiditySamples[MEASUREMENT_COUNT];

static float averageTemperature = 0.0f;
static float averageHumidity = 0.0f;

// ==========================================
// OBLICZANIE ŚREDNIEJ
// ==========================================

static bool calculateAverage() {

    if (sampleCount != MEASUREMENT_COUNT)
        return false;

    float tempSum = 0.0f;
    float humiditySum = 0.0f;

    float tempMin = temperatureSamples[0];
    float tempMax = temperatureSamples[0];

    float humidityMin = humiditySamples[0];
    float humidityMax = humiditySamples[0];

    for (uint8_t i = 0; i < MEASUREMENT_COUNT; i++) {

        float temp = temperatureSamples[i];
        float humidity = humiditySamples[i];

        if (temp < tempMin) tempMin = temp;
        if (temp > tempMax) tempMax = temp;

        if (humidity < humidityMin) humidityMin = humidity;
        if (humidity > humidityMax) humidityMax = humidity;

        tempSum += temp;
        humiditySum += humidity;
    }

    // Odrzucenie pojedynczego minimum i maksimum.
    tempSum -= tempMin;
    tempSum -= tempMax;

    humiditySum -= humidityMin;
    humiditySum -= humidityMax;

    // Srednia z pozostalych 8 probek.
    averageTemperature = tempSum / 8.0f;
    averageHumidity = humiditySum / 8.0f;

    return isfinite(averageTemperature) &&
           isfinite(averageHumidity);
}

// ==========================================
// INICJALIZACJA
// ==========================================

bool initSensorManager() {

    sensorReady = false;

    measurementRunning = false;
    measurementComplete = false;
    measurementValid = false;

    sampleCount = 0;

    if (!sht4.begin()) {

        Serial.println("SensorManager - nie wykryto SHT40");
        return false;
    }

    sht4.setPrecision(SHT4X_HIGH_PRECISION);
    sht4.setHeater(SHT4X_NO_HEATER);

    sensorReady = true;

    Serial.println("SensorManager - SHT40 OK");

    return true;
}

// ==========================================
// ROZPOCZĘCIE POMIARU
// ==========================================

bool startMeasurement() {

    if (!sensorReady)
        return false;

    if (measurementRunning)
        return false;

    measurementRunning = true;

    measurementComplete = false;
    measurementValid = false;

    sampleCount = 0;

    averageTemperature = 0.0f;
    averageHumidity = 0.0f;

    lastSampleTime = millis() - SAMPLE_INTERVAL;

    return true;
}

// ==========================================
// OBSŁUGA POMIARU
// ==========================================

void handleSensorManager() {

    if (!measurementRunning)
        return;

    unsigned long currentTime = millis();

    if (currentTime - lastSampleTime < SAMPLE_INTERVAL)
        return;

    lastSampleTime = currentTime;

    sensors_event_t humidityEvent;
    sensors_event_t temperatureEvent;

    if (!sht4.getEvent(
        &humidityEvent,
        &temperatureEvent
    )) {

        Serial.println("SensorManager - blad odczytu SHT40");

        measurementRunning = false;
        measurementComplete = true;
        measurementValid = false;

        return;
    }

    float temperature = temperatureEvent.temperature;
    float humidity = humidityEvent.relative_humidity;

    if (!isfinite(temperature) ||
        !isfinite(humidity) ||
        temperature < -40.0f ||
        temperature > 125.0f ||
        humidity < 0.0f ||
        humidity > 100.0f) {

        Serial.println("SensorManager - niepoprawny pomiar");

        measurementRunning = false;
        measurementComplete = true;
        measurementValid = false;

        return;
    }

    temperatureSamples[sampleCount] = temperature;
    humiditySamples[sampleCount] = humidity;

    sampleCount++;

    if (sampleCount >= MEASUREMENT_COUNT) {

        measurementRunning = false;
        measurementComplete = true;

        measurementValid = calculateAverage();

        if (!measurementValid) {
            Serial.println("SensorManager - blad obliczania sredniej");
        }
    }
}

// ==========================================
// STATUS POMIARU
// ==========================================

bool isMeasurementComplete() {
    return measurementComplete;
}

bool isMeasurementValid() {
    return measurementComplete && measurementValid;
}

// ==========================================
// ODCZYT WYNIKU
// ==========================================

bool getMeasurementResult(
    float &temperature,
    float &humidity
) {

    if (!isMeasurementValid())
        return false;

    temperature = averageTemperature;
    humidity = averageHumidity;

    return true;
}
