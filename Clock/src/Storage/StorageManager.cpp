#include "StorageManager.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>

// ==========================================
// USTAWIENIA
// ==========================================

static Inkplate* storageDisplay = nullptr;
static bool storageReady = false;

static const char* MEASUREMENTS_HEADER =
    "Timestamp_UTC,Temperature_C,Humidity_Percent";

// ==========================================
// WALIDACJA DATY
// ==========================================

static bool isLeapYear(uint16_t year) {

    return ((year % 4 == 0 && year % 100 != 0) ||
            (year % 400 == 0));
}

static bool isValidDateTime(const RtcDateTime &dt) {

    if (dt.year < 2000 || dt.year > 2099)
        return false;

    if (dt.month < 1 || dt.month > 12)
        return false;

    if (dt.hour > 23 ||
        dt.minute > 59 ||
        dt.second > 59)
        return false;

    static const uint8_t daysInMonth[] = {
        31, 28, 31, 30, 31, 30,
        31, 31, 30, 31, 30, 31
    };

    uint8_t maxDays = daysInMonth[dt.month - 1];

    if (dt.month == 2 && isLeapYear(dt.year))
        maxDays = 29;

    if (dt.day < 1 || dt.day > maxDays)
        return false;

    if (dt.weekday > 6)
        return false;

    return true;
}

// ==========================================
// FORMATOWANIE DATY UTC
// ==========================================

static void formatUtcDateTime(
    const RtcDateTime &dt,
    char* buffer,
    size_t bufferSize
) {

    snprintf(
        buffer,
        bufferSize,
        "%04u-%02u-%02u %02u:%02u:%02u",
        (unsigned)dt.year,
        (unsigned)dt.month,
        (unsigned)dt.day,
        (unsigned)dt.hour,
        (unsigned)dt.minute,
        (unsigned)dt.second
    );
}

// ==========================================
// NAZWA PLIKU CSV
// ==========================================

static void getMeasurementsFileName(
    const RtcDateTime &dt,
    char* buffer,
    size_t bufferSize
) {

    snprintf(
        buffer,
        bufferSize,
        "/Measurements_%04u-%02u.csv",
        (unsigned)dt.year,
        (unsigned)dt.month
    );
}

// ==========================================
// OBSLUGA KARTY
// ==========================================

static bool beginCard() {

    if (storageDisplay == nullptr)
        return false;

    bool result = storageDisplay->sdCardInit() != 0;

    storageReady = result;

    return result;
}

static void endCard() {

    // Karta pozostaje zasilana między operacjami.
    // Usypianie karty pozostawiamy na późniejszy etap.

}

// ==========================================
// INICJALIZACJA
// ==========================================

bool initStorageManager(Inkplate &display) {

    storageDisplay = &display;

    if (!beginCard()) {

        Serial.println("StorageManager - blad inicjalizacji karty");

        endCard();
        return false;
    }

    bool testPassed = false;

    // ======================================
    // TEST ZAPISU
    // ======================================

    SdFile testFile;

    if (testFile.open(
        "/SD_TEST.txt",
        O_WRITE | O_CREAT | O_TRUNC
    )) {

        const char test[] = "SD WORKS";

        bool written =
            testFile.write(
                (const uint8_t*)test,
                sizeof(test) - 1
            ) == sizeof(test) - 1;

        bool synced = written && testFile.sync();

        testFile.close();

        // ==================================
        // TEST ODCZYTU
        // ==================================

        if (synced) {

            SdFile readFile;

            if (readFile.open("/SD_TEST.txt", O_RDONLY)) {

                char buffer[20] = {0};

                int count = readFile.read(
                    buffer,
                    sizeof(buffer) - 1
                );

                readFile.close();

                testPassed =
                    count == (int)(sizeof(test) - 1) &&
                    strcmp(buffer, test) == 0;
            }
        }
    }

    endCard();

    if (!testPassed) {

        Serial.println("StorageManager - test karty SD nieudany");

        storageReady = false;
        return false;
    }

    storageReady = true;

    Serial.println("StorageManager - test karty SD OK");
    Serial.println("StorageManager gotowy");

    return true;
}

// ==========================================
// STATUS
// ==========================================

bool isStorageReady() {

    return storageReady;
}

// ==========================================
// KASOWANIE HISTORII POMIAROW
// ==========================================

bool clearWeatherHistory(WeatherData &data) {

    if (!beginCard()) {
        Serial.println("StorageManager - brak karty SD podczas kasowania historii");
        endCard();
        return false;
    }

    SdFat &sd = storageDisplay->getSdFat();
    SdFile root;
    SdFile entry;

    if (!root.open("/")) {
        Serial.println("StorageManager - nie mozna otworzyc katalogu glownego SD");
        endCard();
        return false;
    }

    // Zbieramy wyłącznie pliki pomiarowe:
    // Measurements_YYYY-MM.csv
    // Pozostałe pliki CSV (w tym Battery_YYYY-MM.csv) pozostają bez zmian.
    char measurementFiles[64][64];
    size_t measurementCount = 0;
    bool scanOk = true;

    while (entry.openNext(&root, O_RDONLY)) {
        if (!entry.isDir()) {
            char name[64] = {0};

            if (entry.getName(name, sizeof(name))) {
                const size_t len = strlen(name);

                bool isMeasurementFile =
                    len == 24 &&
                    strncmp(name, "Measurements_", 13) == 0 &&
                    name[13] >= '0' && name[13] <= '9' &&
                    name[14] >= '0' && name[14] <= '9' &&
                    name[15] >= '0' && name[15] <= '9' &&
                    name[16] >= '0' && name[16] <= '9' &&
                    name[17] == '-' &&
                    name[18] >= '0' && name[18] <= '9' &&
                    name[19] >= '0' && name[19] <= '9' &&
                    strcmp(name + 20, ".csv") == 0;

                if (isMeasurementFile) {
                    if (measurementCount < 64) {
                        if (name[0] == '/') {
                            strncpy(
                                measurementFiles[measurementCount],
                                name,
                                sizeof(measurementFiles[measurementCount]) - 1
                            );
                        } else {
                            snprintf(
                                measurementFiles[measurementCount],
                                sizeof(measurementFiles[measurementCount]),
                                "/%s",
                                name
                            );
                        }

                        measurementCount++;
                    } else {
                        scanOk = false;
                    }
                }
            }
        }

        entry.close();
    }

    root.close();

    if (!scanOk) {
        Serial.println("StorageManager - zbyt wiele plikow pomiarowych; przerwano kasowanie");
        endCard();
        return false;
    }

    bool deleteOk = true;

    for (size_t i = 0; i < measurementCount; i++) {
        if (!sd.remove(measurementFiles[i])) {
            Serial.print("StorageManager - nie udalo sie usunac: ");
            Serial.println(measurementFiles[i]);
            deleteOk = false;
        }
    }

    endCard();

    if (!deleteOk) {
        // Nie czyścimy RAM, jeśli choć jeden plik pomiarowy pozostał na karcie.
        return false;
    }

    data.historyCount = 0;
    data.tempStatisticsValid = false;
    data.humStatisticsValid = false;
    data.statisticsValid = false;
    data.tempAverage = 0.0f;
    data.humAverage = 0.0f;
    data.tempMinTime[0] = '\0';
    data.tempMaxTime[0] = '\0';
    data.humMinTime[0] = '\0';
    data.humMaxTime[0] = '\0';

    Serial.print("StorageManager - usunieto plikow pomiarowych: ");
    Serial.println((unsigned)measurementCount);

    return true;
}


// ==========================================
// ZAPIS POMIARU
// ==========================================

bool appendWeatherRecord(
    const RtcDateTime &dateTime,
    float temperature,
    float humidity
) {

    // ======================================
    // WALIDACJA DATY
    // ======================================

    if (!isValidDateTime(dateTime)) {

        Serial.println("StorageManager - niepoprawna data");

        return false;
    }

    // ======================================
    // WALIDACJA POMIAROW
    // ======================================

    if (!isfinite(temperature) ||
        !isfinite(humidity) ||
        humidity < 0.0f ||
        humidity > 100.0f ||
        temperature < -100.0f ||
        temperature > 150.0f) {

        Serial.println("StorageManager - niepoprawne dane pomiarowe");

        return false;
    }

    // ======================================
    // INICJALIZACJA SD
    // ======================================

    if (!beginCard()) {

        Serial.println("StorageManager - karta niedostepna");

        endCard();
        return false;
    }

    char fileName[40];

    getMeasurementsFileName(
        dateTime,
        fileName,
        sizeof(fileName)
    );

    // ======================================
    // OTWARCIE PLIKU
    // ======================================

    SdFile file;

    if (!file.open(
        fileName,
        O_RDWR | O_CREAT
    )) {

        Serial.println("StorageManager - blad otwarcia CSV");

        endCard();
        return false;
    }

    uint32_t fileSize = file.fileSize();

    // ======================================
    // NOWY PLIK - NAGLOWEK
    // ======================================

    if (fileSize == 0) {

        if (!file.seekSet(0)) {

            file.close();
            endCard();

            Serial.println("StorageManager - blad pozycjonowania CSV");

            return false;
        }

        if (file.println(MEASUREMENTS_HEADER) == 0) {

            Serial.println("StorageManager - blad zapisu naglowka CSV");

            file.close();
            endCard();

            return false;
        }

        if (!file.sync()) {

            Serial.println("StorageManager - blad synchronizacji naglowka");

            file.close();
            endCard();

            return false;
        }

        fileSize = file.fileSize();
    }

    // ======================================
    // KONTROLA OSTATNIEGO ZNAKU
    // ======================================

    if (fileSize > 0) {

        if (!file.seekSet(fileSize - 1)) {

            Serial.println("StorageManager - blad odczytu konca CSV");

            file.close();
            endCard();

            return false;
        }

        int lastByte = file.read();

        if (lastByte != '\n') {

            Serial.println("StorageManager - niekompletny ostatni rekord");

            file.close();
            endCard();

            return false;
        }
    }

    // ======================================
    // PRZEJSCIE NA KONIEC PLIKU
    // ======================================

    if (!file.seekEnd()) {

        Serial.println("StorageManager - blad przejscia na koniec CSV");

        file.close();
        endCard();

        return false;
    }

    // ======================================
    // FORMATOWANIE REKORDU
    // ======================================

    char timestamp[24];

    formatUtcDateTime(
        dateTime,
        timestamp,
        sizeof(timestamp)
    );

    char record[80];

    int length = snprintf(
        record,
        sizeof(record),
        "%s,%.1f,%.1f\n",
        timestamp,
        (double)temperature,
        (double)humidity
    );

    if (length <= 0 || length >= (int)sizeof(record)) {

        Serial.println("StorageManager - blad formatowania rekordu");

        file.close();
        endCard();

        return false;
    }

    // ======================================
    // ZAPIS
    // ======================================

    size_t written = file.write(
        (const uint8_t*)record,
        length
    );

    bool success = (written == (size_t)length);

    if (success) {
        success = file.sync();
    }

    file.close();

    endCard();

    if (!success) {

        Serial.println("StorageManager - blad zapisu CSV");
    }

    return success;
}

// ==========================================
// KONWERSJA DATY UTC NA LICZBE SEKUND
// ==========================================

static int64_t dateTimeToSeconds(const RtcDateTime &dt) {

    // Liczba dni od 01.01.2000.
    // Uwzględnia lata przestępne, w tym rok 2000.

    int64_t year = dt.year;

    int64_t days =
        365LL * (year - 2000LL);

    days +=
        (year - 1) / 4 -
        1999 / 4;

    days -=
        (year - 1) / 100 -
        1999 / 100;

    days +=
        (year - 1) / 400 -
        1999 / 400;

    static const uint16_t daysBeforeMonth[] = {
        0, 31, 59, 90, 120, 151,
        181, 212, 243, 273, 304, 334
    };

    days += daysBeforeMonth[dt.month - 1];

    if (dt.month > 2 && isLeapYear(dt.year))
        days++;

    days += dt.day - 1;

    return days * 86400LL +
           (int64_t)dt.hour * 3600LL +
           (int64_t)dt.minute * 60LL +
           dt.second;
}


// ==========================================
// HISTORIA NAPIĘCIA AKUMULATORA
// ==========================================

bool appendBatteryVoltageRecord(
    const RtcDateTime &dateTime,
    float voltage
) {
    if (!isValidDateTime(dateTime) || !isfinite(voltage) ||
        voltage < 0.1f || voltage > 6.0f) {
        Serial.println("StorageManager - niepoprawny pomiar napiecia");
        return false;
    }

    if (!beginCard()) {
        Serial.println("StorageManager - karta niedostepna dla historii baterii");
        endCard();
        return false;
    }

    char fileName[40];
    snprintf(fileName, sizeof(fileName), "/Battery_%04u-%02u.csv",
             (unsigned)dateTime.year, (unsigned)dateTime.month);

    SdFile file;
    if (!file.open(fileName, O_RDWR | O_CREAT)) {
        endCard();
        Serial.println("StorageManager - blad otwarcia historii baterii");
        return false;
    }

    uint32_t fileSize = file.fileSize();
    if (fileSize == 0) {
        if (!file.seekSet(0) ||
            file.println("Timestamp_UTC,Battery_Voltage_V") == 0 ||
            !file.sync()) {
            file.close();
            endCard();
            return false;
        }
        fileSize = file.fileSize();
    }

    if (fileSize > 0) {
        if (!file.seekSet(fileSize - 1) || file.read() != '\n') {
            file.close();
            endCard();
            Serial.println("StorageManager - niekompletny rekord historii baterii");
            return false;
        }
    }

    if (!file.seekEnd()) {
        file.close();
        endCard();
        return false;
    }

    char timestamp[24];
    formatUtcDateTime(dateTime, timestamp, sizeof(timestamp));

    char record[64];
    int length = snprintf(record, sizeof(record), "%s,%.3f",
                          timestamp, (double)voltage);

    bool result = length > 0 && (size_t)length < sizeof(record) &&
                  file.println(record) > 0 && file.sync();

    file.close();
    endCard();

    if (!result) {
        Serial.println("StorageManager - blad zapisu historii baterii");
    }
    return result;
}

bool clearBatteryVoltageHistory() {
    if (!beginCard()) {
        Serial.println("StorageManager - brak karty SD podczas kasowania historii baterii");
        endCard();
        return false;
    }

    SdFat &sd = storageDisplay->getSdFat();
    SdFile root;
    SdFile entry;

    if (!root.open("/")) {
        endCard();
        return false;
    }

    char files[64][40];
    size_t count = 0;
    bool scanOk = true;

    while (entry.openNext(&root, O_RDONLY)) {
        if (!entry.isDir()) {
            char name[64] = {0};
            if (entry.getName(name, sizeof(name))) {
                const char* clean = name;
                while (*clean == '/') ++clean;

                // Battery_YYYY-MM.csv
                if (strlen(clean) == 19 &&
                    strncmp(clean, "Battery_", 8) == 0 &&
                    clean[8] >= '0' && clean[8] <= '9' &&
                    clean[9] >= '0' && clean[9] <= '9' &&
                    clean[10] >= '0' && clean[10] <= '9' &&
                    clean[11] >= '0' && clean[11] <= '9' &&
                    clean[12] == '-' &&
                    clean[13] >= '0' && clean[13] <= '9' &&
                    clean[14] >= '0' && clean[14] <= '9' &&
                    strcmp(clean + 15, ".csv") == 0) {
                    if (count < 64) {
                        snprintf(files[count], sizeof(files[count]), "/%s", clean);
                        ++count;
                    } else {
                        scanOk = false;
                    }
                }
            }
        }
        entry.close();
    }
    root.close();

    if (!scanOk) {
        endCard();
        return false;
    }

    bool deleteOk = true;
    for (size_t i = 0; i < count; ++i) {
        if (!sd.remove(files[i])) {
            Serial.print("StorageManager - nie udalo sie usunac ");
            Serial.println(files[i]);
            deleteOk = false;
        }
    }

    endCard();
    Serial.printf("StorageManager - usunieto plikow historii baterii: %u\n",
                  (unsigned)count);
    return deleteOk;
}

// ==========================================
// ODCZYT HISTORII POMIAROW Z OSTATNICH 24 GODZIN
// ==========================================

bool loadWeatherHistory(WeatherData &data) {

    data.historyCount = 0;
    data.measurementValid = false;

    if (!beginCard()) {

        Serial.println("StorageManager - karta niedostepna");
        return false;
    }

    RtcDateTime now;

    if (storageDisplay == nullptr ||
        !readRtcDateTime(*storageDisplay, now) ||
        !isValidDateTime(now)) {

        endCard();

        Serial.println("StorageManager - blad odczytu RTC");
        return false;
    }

    const int64_t currentSeconds =
        dateTimeToSeconds(now);

    const int64_t oldestSeconds =
        currentSeconds - 86400LL;

    float tempBuffer[MAX_HISTORY_COUNT];
    float humBuffer[MAX_HISTORY_COUNT];
    int64_t timestampBuffer[MAX_HISTORY_COUNT];

    int count = 0;

    // Biezacy i poprzedni miesiac.

    for (int monthOffset = 1; monthOffset >= 0; monthOffset--) {

        RtcDateTime fileDate = now;

        if (monthOffset == 1) {

            if (fileDate.month == 1) {
                fileDate.month = 12;
                fileDate.year--;
            } else {
                fileDate.month--;
            }
        }

        char fileName[40];

        getMeasurementsFileName(
            fileDate,
            fileName,
            sizeof(fileName)
        );

        SdFile file;

        if (!file.open(fileName, O_RDONLY))
            continue;

        char line[100];

        // Pomijamy naglowek CSV.

        if (file.fgets(line, sizeof(line)) <= 0) {
            file.close();
            continue;
        }

        while (file.fgets(line, sizeof(line)) > 0) {

            unsigned year, month, day;
            unsigned hour, minute, second;

            float temperature;
            float humidity;

            if (sscanf(
                line,
                "%4u-%2u-%2u %2u:%2u:%2u,%f,%f",
                &year,
                &month,
                &day,
                &hour,
                &minute,
                &second,
                &temperature,
                &humidity
            ) != 8) {
                continue;
            }

            RtcDateTime recordDate;

            recordDate.year = year;
            recordDate.month = month;
            recordDate.day = day;
            recordDate.hour = hour;
            recordDate.minute = minute;
            recordDate.second = second;
            recordDate.weekday = 0;

            if (!isValidDateTime(recordDate))
                continue;

            if (!isfinite(temperature) ||
                !isfinite(humidity) ||
                temperature < -100.0f ||
                temperature > 150.0f ||
                humidity < 0.0f ||
                humidity > 100.0f) {
                continue;
            }

            int64_t recordSeconds =
                dateTimeToSeconds(recordDate);

            if (recordSeconds < oldestSeconds ||
                recordSeconds > currentSeconds) {
                continue;
            }

            if (count >= MAX_HISTORY_COUNT) {

                memmove(
                    tempBuffer,
                    tempBuffer + 1,
                    sizeof(float) * (MAX_HISTORY_COUNT - 1)
                );

                memmove(
                    humBuffer,
                    humBuffer + 1,
                    sizeof(float) * (MAX_HISTORY_COUNT - 1)
                );

                memmove(
                    timestampBuffer,
                    timestampBuffer + 1,
                    sizeof(int64_t) * (MAX_HISTORY_COUNT - 1)
                );

                count = MAX_HISTORY_COUNT - 1;
            }

            tempBuffer[count] = temperature;
            humBuffer[count] = humidity;
            timestampBuffer[count] = recordSeconds;

            count++;
        }

        file.close();
    }

    endCard();

    // Przekazanie historii do WeatherData.

    for (int i = 0; i < count; i++) {

        data.tempHistory[i] = tempBuffer[i];
        data.humHistory[i] = humBuffer[i];
        data.historyTimestamp[i] = timestampBuffer[i];
    }

    data.historyCount = count;

    if (count > 0) {

        // Historia sluzy do wykresow i statystyk.
        // Nie traktujemy ostatniego rekordu CSV jako biezacego
        // pomiaru czujnika po uruchomieniu zegara.
        // measurementValid pozostaje false do pierwszego
        // rzeczywistego odczytu czujnika.

        Serial.println("StorageManager - historia CSV odczytana");

        return true;
    }

    Serial.println("StorageManager - brak pomiarow z ostatnich 24 godzin");

    return false;
}

// ==========================================
// ODCZYT REKORDOW Z OSTATNICH 7 DNI
// ==========================================

// ==========================================
// PARSOWANIE POJEDYNCZEJ WARTOSCI CSV
// ==========================================

static bool parseCsvFloat(
    const char* text,
    float minimum,
    float maximum,
    float &value
) {
    if (text == nullptr)
        return false;

    while (*text == ' ' || *text == '\t')
        text++;

    if (*text == '\0' || *text == '\r' || *text == '\n')
        return false;

    char* end = nullptr;
    float parsed = strtof(text, &end);

    if (end == text || !isfinite(parsed))
        return false;

    while (*end == ' ' || *end == '\t' ||
           *end == '\r' || *end == '\n') {
        end++;
    }

    if (*end != '\0' || parsed < minimum || parsed > maximum)
        return false;

    value = parsed;
    return true;
}

bool forEachWeatherRecordLast7Days(
    WeatherRecordCallback callback,
    void* context
) {

    if (callback == nullptr) {
        Serial.println("StorageManager - pusty callback");
        return false;
    }

    if (!beginCard()) {
        Serial.println("StorageManager - karta niedostepna");
        return false;
    }

    RtcDateTime now;

    if (storageDisplay == nullptr ||
        !readRtcDateTime(*storageDisplay, now) ||
        !isValidDateTime(now)) {

        endCard();

        Serial.println("StorageManager - blad odczytu RTC");
        return false;
    }

    const int64_t currentSeconds =
        dateTimeToSeconds(now);

    const int64_t oldestSeconds =
        currentSeconds - 7LL * 86400LL;

    // Historia siedmiodniowa może obejmować
    // bieżący i poprzedni miesiąc.

    for (int monthOffset = 1; monthOffset >= 0; monthOffset--) {

        RtcDateTime fileDate = now;

        if (monthOffset == 1) {

            if (fileDate.month == 1) {
                fileDate.month = 12;
                fileDate.year--;
            } else {
                fileDate.month--;
            }
        }

        char fileName[40];

        getMeasurementsFileName(
            fileDate,
            fileName,
            sizeof(fileName)
        );

        SdFile file;

        // Brak pliku miesięcznego nie jest błędem.
        if (!file.open(fileName, O_RDONLY))
            continue;

        char line[100];

        // Pominięcie nagłówka CSV.

        if (file.fgets(line, sizeof(line)) <= 0) {
            file.close();
            continue;
        }

        while (file.fgets(line, sizeof(line)) > 0) {

            // Rozdzielenie trzech pol CSV pozwala niezaleznie
            // ocenic temperature i wilgotnosc.
            char* firstComma = strchr(line, ',');
            if (firstComma == nullptr)
                continue;

            char* secondComma = strchr(firstComma + 1, ',');
            if (secondComma == nullptr)
                continue;

            *firstComma = '\0';
            *secondComma = '\0';

            unsigned year;
            unsigned month;
            unsigned day;
            unsigned hour;
            unsigned minute;
            unsigned second;

            if (sscanf(
                line,
                "%4u-%2u-%2u %2u:%2u:%2u",
                &year,
                &month,
                &day,
                &hour,
                &minute,
                &second
            ) != 6) {
                continue;
            }

            RtcDateTime recordDate;

            recordDate.year = year;
            recordDate.month = month;
            recordDate.day = day;
            recordDate.hour = hour;
            recordDate.minute = minute;
            recordDate.second = second;
            recordDate.weekday = 0;

            if (!isValidDateTime(recordDate))
                continue;

            int64_t recordSeconds =
                dateTimeToSeconds(recordDate);

            if (recordSeconds < oldestSeconds ||
                recordSeconds > currentSeconds) {
                continue;
            }

            float temperature = NAN;
            float humidity = NAN;

            bool temperatureValid = parseCsvFloat(
                firstComma + 1,
                -100.0f,
                150.0f,
                temperature
            );

            bool humidityValid = parseCsvFloat(
                secondComma + 1,
                0.0f,
                100.0f,
                humidity
            );

            // Rekord jest przydatny, gdy poprawna jest
            // przynajmniej jedna z dwoch wielkosci.
            if (!temperatureValid && !humidityValid)
                continue;

            // Niepoprawna wartosc pozostaje NAN. Moduł
            // statystyk pominie ja niezaleznie od drugiej.
            callback(
                recordDate,
                temperature,
                humidity,
                context
            );
        }

        file.close();
    }

    endCard();

    Serial.println("StorageManager - odczyt historii 7 dni zakonczony");

    return true;
}


// ==========================================
// ODCZYT HISTORII POGODOWEJ Z DOWOLNEGO ZAKRESU
// ==========================================

static bool isMeasurementsMonthlyFile(const char* name) {
    if (name == nullptr || strlen(name) != 24) return false;
    if (strncmp(name, "Measurements_", 13) != 0) return false;
    for (int i = 13; i < 17; ++i)
        if (name[i] < '0' || name[i] > '9') return false;
    if (name[17] != '-') return false;
    if (name[18] < '0' || name[18] > '9' ||
        name[19] < '0' || name[19] > '9') return false;
    int month = (name[18] - '0') * 10 + (name[19] - '0');
    return month >= 1 && month <= 12 && strcmp(name + 20, ".csv") == 0;
}

static bool isBatteryMonthlyFile(const char* name) {
    if (name == nullptr || strlen(name) != 19) return false;
    if (strncmp(name, "Battery_", 8) != 0) return false;
    for (int i = 8; i < 12; ++i)
        if (name[i] < '0' || name[i] > '9') return false;
    if (name[12] != '-') return false;
    if (name[13] < '0' || name[13] > '9' ||
        name[14] < '0' || name[14] > '9') return false;
    int month = (name[13] - '0') * 10 + (name[14] - '0');
    return month >= 1 && month <= 12 && strcmp(name + 15, ".csv") == 0;
}

static bool parseHistoryDateTime(char* text, RtcDateTime& dateTime) {
    unsigned year, month, day, hour, minute, second;
    if (sscanf(text, "%4u-%2u-%2u %2u:%2u:%2u",
               &year, &month, &day, &hour, &minute, &second) != 6) {
        return false;
    }
    dateTime.year = year;
    dateTime.month = month;
    dateTime.day = day;
    dateTime.hour = hour;
    dateTime.minute = minute;
    dateTime.second = second;
    dateTime.weekday = 0;
    return isValidDateTime(dateTime);
}

bool forEachWeatherRecordInRange(
    int64_t startSeconds,
    int64_t endSeconds,
    WeatherRecordCallback callback,
    void* context
) {
    if (callback == nullptr || startSeconds > endSeconds || !beginCard()) {
        endCard();
        return false;
    }

    SdFile root;
    if (!root.open("/")) {
        endCard();
        return false;
    }

    SdFile entry;
    while (entry.openNext(&root, O_RDONLY)) {
        char name[64] = {0};
        bool candidate = false;
        if (!entry.isDir() && entry.getName(name, sizeof(name))) {
            const char* clean = name;
            while (*clean == '/') ++clean;
            candidate = isMeasurementsMonthlyFile(clean);
            if (candidate) {
                char path[40];
                snprintf(path, sizeof(path), "/%s", clean);
                entry.close();

                SdFile file;
                if (file.open(path, O_RDONLY)) {
                    char line[120];
                    if (file.fgets(line, sizeof(line)) > 0) {
                        while (file.fgets(line, sizeof(line)) > 0) {
                            char* firstComma = strchr(line, ',');
                            if (firstComma == nullptr) continue;
                            char* secondComma = strchr(firstComma + 1, ',');
                            if (secondComma == nullptr) continue;
                            *firstComma = '\0';
                            *secondComma = '\0';

                            RtcDateTime recordDate;
                            if (!parseHistoryDateTime(line, recordDate)) continue;
                            int64_t recordSeconds = dateTimeToSeconds(recordDate);
                            if (recordSeconds < startSeconds || recordSeconds > endSeconds) continue;

                            float temperature = NAN;
                            float humidity = NAN;
                            bool tempOk = parseCsvFloat(firstComma + 1, -100.0f, 150.0f, temperature);
                            bool humOk = parseCsvFloat(secondComma + 1, 0.0f, 100.0f, humidity);
                            if (tempOk || humOk) callback(recordDate, temperature, humidity, context);
                        }
                    }
                    file.close();
                }
                continue;
            }
        }
        entry.close();
    }

    root.close();
    endCard();
    return true;
}

bool forEachBatteryVoltageRecordInRange(
    int64_t startSeconds,
    int64_t endSeconds,
    BatteryRecordCallback callback,
    void* context
) {
    if (callback == nullptr || startSeconds > endSeconds || !beginCard()) {
        endCard();
        return false;
    }

    SdFile root;
    if (!root.open("/")) {
        endCard();
        return false;
    }

    SdFile entry;
    while (entry.openNext(&root, O_RDONLY)) {
        char name[64] = {0};
        bool candidate = false;
        if (!entry.isDir() && entry.getName(name, sizeof(name))) {
            const char* clean = name;
            while (*clean == '/') ++clean;
            candidate = isBatteryMonthlyFile(clean);
            if (candidate) {
                char path[40];
                snprintf(path, sizeof(path), "/%s", clean);
                entry.close();

                SdFile file;
                if (file.open(path, O_RDONLY)) {
                    char line[100];
                    if (file.fgets(line, sizeof(line)) > 0) {
                        while (file.fgets(line, sizeof(line)) > 0) {
                            char* comma = strchr(line, ',');
                            if (comma == nullptr) continue;
                            *comma = '\0';

                            RtcDateTime recordDate;
                            if (!parseHistoryDateTime(line, recordDate)) continue;
                            int64_t recordSeconds = dateTimeToSeconds(recordDate);
                            if (recordSeconds < startSeconds || recordSeconds > endSeconds) continue;

                            float voltage = NAN;
                            if (parseCsvFloat(comma + 1, 0.1f, 6.0f, voltage)) {
                                callback(recordDate, voltage, context);
                            }
                        }
                    }
                    file.close();
                }
                continue;
            }
        }
        entry.close();
    }

    root.close();
    endCard();
    return true;
}

// ==========================================
// ZAPIS OSTATNIEJ SYNCHRONIZACJI
// ==========================================

bool saveLastTimeUpdate(
    const RtcDateTime &dateTime,
    const char* source
) {

    if (!isValidDateTime(dateTime)) {

        Serial.println("StorageManager - niepoprawna data synchronizacji");

        return false;
    }

    if (!beginCard()) {

        Serial.println("StorageManager - karta niedostepna");

        endCard();
        return false;
    }

    const char* safeSource = "UNKNOWN";

    if (source != nullptr) {

        if (strcmp(source, "NTP") == 0)
            safeSource = "NTP";

        else if (strcmp(source, "MANUAL") == 0)
            safeSource = "MANUAL";
    }

    char timestamp[24];

    formatUtcDateTime(
        dateTime,
        timestamp,
        sizeof(timestamp)
    );

    char contents[100];

    int length = snprintf(
        contents,
        sizeof(contents),
        "LastTimeUpdate_UTC=%s\nSource=%s\n",
        timestamp,
        safeSource
    );

    if (length <= 0 || length >= (int)sizeof(contents)) {

        Serial.println("StorageManager - blad formatowania synchronizacji");

        endCard();
        return false;
    }

    // ======================================
    // PLIK TYMCZASOWY
    // ======================================

    SdFile file;

    if (!file.open(
        "/LastTimeUpdate.tmp",
        O_WRITE | O_CREAT | O_TRUNC
    )) {

        Serial.println("StorageManager - blad tworzenia pliku synchronizacji");

        endCard();
        return false;
    }

    bool success =
        file.write((const uint8_t*)contents, length) ==
        (size_t)length;

    if (success)
        success = file.sync();

    file.close();

    // ======================================
    // ZASTAPIENIE POPRZEDNIEGO PLIKU
    // ======================================

    if (success) {

        SdFat &sd = storageDisplay->getSdFat();

        sd.remove("/LastTimeUpdate.txt");

        success = sd.rename(
            "/LastTimeUpdate.tmp",
            "/LastTimeUpdate.txt"
        );
    }

    endCard();

    if (!success) {

        Serial.println("StorageManager - blad zapisu synchronizacji");
    }

    return success;
}

// ==========================================
// ODCZYT OSTATNIEJ SYNCHRONIZACJI
// ==========================================

bool readLastTimeUpdate(
    char* buffer,
    size_t bufferSize
) {

    if (buffer == nullptr || bufferSize < 2)
        return false;

    buffer[0] = '\0';

    if (!beginCard()) {

        Serial.println("StorageManager - karta niedostepna");

        endCard();
        return false;
    }

    SdFile file;

    if (!file.open(
        "/LastTimeUpdate.txt",
        O_RDONLY
    )) {

        endCard();

        // Brak pliku może oznaczać pierwsze uruchomienie.
        return false;
    }

    int bytesRead = file.read(
        buffer,
        bufferSize - 1
    );

    file.close();

    endCard();

    if (bytesRead <= 0) {

        buffer[0] = '\0';

        Serial.println("StorageManager - blad odczytu synchronizacji");

        return false;
    }

    buffer[bytesRead] = '\0';

    return true;
}
