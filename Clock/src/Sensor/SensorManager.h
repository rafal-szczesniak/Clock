#ifndef SENSOR_MANAGER_H
#define SENSOR_MANAGER_H

// Inicjalizacja czujnika SHT40.
bool initSensorManager();

// Rozpoczecie nowej serii pomiarowej.
bool startMeasurement();

// Obsluga serii pomiarowej w glownej petli.
void handleSensorManager();

// Status i wynik serii.
bool isMeasurementComplete();
bool isMeasurementValid();

bool getMeasurementResult(
    float &temperature,
    float &humidity
);

#endif
