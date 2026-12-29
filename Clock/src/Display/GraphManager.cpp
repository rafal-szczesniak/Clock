#include "GraphManager.h"
#include "../Time/TimeManager.h"

#include <Arduino.h>
#include <math.h>
#include <stdint.h>

namespace {

const int GRAPH_TOP = 464;
const int GRAPH_BOTTOM = 659;
const int GRAPH_DIVISIONS = 5;
// TimeManager zwraca Unix UTC; historia używa sekund od 01.01.2000.
const int64_t UNIX_TO_2000_SECONDS = 946684800LL;

struct GraphArea {
    int left;
    int right;
    float minimum;
    float maximum;
    const char* title;
    bool humidity;
};

const GraphArea temperatureGraph = {
    54, 421, 10.0f, 60.0f, "Temperatura (C)", false
};

const GraphArea humidityGraph = {
    485, 852, 0.0f, 100.0f, "Wilgotnosc (%)", true
};

bool isValidGraphValue(float value, bool humidity) {
    if (!isfinite(value)) return false;

    if (humidity) {
        return value >= 0.0f && value <= 100.0f;
    }

    return value >= -40.0f && value <= 125.0f;
}

void calculateGraphScale(
    const WeatherData& data,
    int count,
    bool temperature,
    int64_t currentTimestamp,
    const GraphArea& area,
    float& minimum,
    float& maximum
) {
    bool foundValue = false;
    float rawMinimum = 0.0f;
    float rawMaximum = 0.0f;

    for (int i = 0; i < count; ++i) {
        const int64_t age = currentTimestamp - data.historyTimestamp[i];
        if (age < 0 || age >= 86400LL) continue;

        const float value = temperature
            ? data.tempHistory[i]
            : data.humHistory[i];

        if (!isValidGraphValue(value, !temperature)) continue;

        if (!foundValue) {
            rawMinimum = value;
            rawMaximum = value;
            foundValue = true;
        } else {
            if (value < rawMinimum) rawMinimum = value;
            if (value > rawMaximum) rawMaximum = value;
        }
    }

    // Gdy brak danych dla danej osi, pozostawiamy dotychczasowy zakres
    // jako czytelną skalę pustego wykresu.
    if (!foundValue) {
        minimum = area.minimum;
        maximum = area.maximum;
        return;
    }

    // Margines 2 jednostek po obu stronach, a nastepnie
    // zaokraglenie na zewnatrz do wielokrotnosci 5.
    minimum = floorf((rawMinimum - 2.0f) / 5.0f) * 5.0f;
    maximum = ceilf((rawMaximum + 2.0f) / 5.0f) * 5.0f;

    if (maximum <= minimum) {
        minimum -= 5.0f;
        maximum += 5.0f;
    }
}

int valueToY(float value, const GraphArea& area) {
    if (!isfinite(value)) return GRAPH_BOTTOM;

    if (value < area.minimum) value = area.minimum;
    if (value > area.maximum) value = area.maximum;

    const float fraction =
        (value - area.minimum) / (area.maximum - area.minimum);

    return GRAPH_BOTTOM - static_cast<int>(
        fraction * (GRAPH_BOTTOM - GRAPH_TOP) + 0.5f
    );
}

void drawDashedHorizontalLine(
    Inkplate& display, int x1, int x2, int y
) {
    const int dashLength = 6;
    const int gapLength = 5;

    for (int x = x1; x <= x2; x += dashLength + gapLength) {
        int endX = x + dashLength - 1;
        if (endX > x2) endX = x2;

        display.drawFastHLine(
            x, y, endX - x + 1, BLACK
        );
    }
}

void drawOneGraph(
    Inkplate& display,
    const WeatherData& data,
    const GraphArea& area,
    int count,
    bool temperature,
    int64_t currentTimestamp
) {
    GraphArea scaledArea = area;
    calculateGraphScale(
        data,
        count,
        temperature,
        currentTimestamp,
        area,
        scaledArea.minimum,
        scaledArea.maximum
    );

    display.setFont(nullptr);
    display.setTextColor(BLACK);
    display.setTextSize(2);

    // Wyrownanie tytulu do srodka obszaru wykresu.
    int16_t titleX1 = 0;
    int16_t titleY1 = 0;
    uint16_t titleWidth = 0;
    uint16_t titleHeight = 0;
    display.getTextBounds(
        area.title, 0, 0,
        &titleX1, &titleY1, &titleWidth, &titleHeight
    );
    const int titleX =
        area.left + (area.right - area.left + 1 - titleWidth) / 2;
    display.setCursor(titleX, 378);
    display.print(area.title);

    // Podzialka osi Y i przerywana siatka - 6 wartosci jak w telefonie.
    for (int division = 0; division <= GRAPH_DIVISIONS; ++division) {
        const int y = GRAPH_TOP +
            division * (GRAPH_BOTTOM - GRAPH_TOP) / GRAPH_DIVISIONS;

        drawDashedHorizontalLine(
            display, area.left + 2, area.right - 2, y
        );

        const float value = scaledArea.maximum -
            division * (scaledArea.maximum - scaledArea.minimum) /
            GRAPH_DIVISIONS;

        // Odpowiednik JavaScript Math.round() uzywanego na stronie WWW.
        const int roundedValue = static_cast<int>(floorf(value + 0.5f));
        char label[12];
        snprintf(label, sizeof(label), "%d", roundedValue);

        // Wieksze, pogrubione optycznie opisy skali.
        display.setTextSize(2);
        int16_t labelX1 = 0;
        int16_t labelY1 = 0;
        uint16_t labelWidth = 0;
        uint16_t labelHeight = 0;
        display.getTextBounds(
            label, 0, 0,
            &labelX1, &labelY1, &labelWidth, &labelHeight
        );
        const int labelX = area.left - static_cast<int>(labelWidth) - 7;
        display.setCursor(labelX, y - 7);
        display.print(label);
        display.setCursor(labelX + 1, y - 7);
        display.print(label);
        display.setTextSize(1);
    }

    // Ramka pola wykresu - grubosc 2 px.
    display.drawFastVLine(
        area.left, GRAPH_TOP, GRAPH_BOTTOM - GRAPH_TOP + 1, BLACK
    );
    display.drawFastVLine(
        area.left + 1, GRAPH_TOP, GRAPH_BOTTOM - GRAPH_TOP + 1, BLACK
    );
    display.drawFastVLine(
        area.right, GRAPH_TOP, GRAPH_BOTTOM - GRAPH_TOP + 1, BLACK
    );
    display.drawFastVLine(
        area.right - 1, GRAPH_TOP, GRAPH_BOTTOM - GRAPH_TOP + 1, BLACK
    );
    display.drawFastHLine(
        area.left, GRAPH_TOP, area.right - area.left + 1, BLACK
    );
    display.drawFastHLine(
        area.left, GRAPH_TOP + 1, area.right - area.left + 1, BLACK
    );
    display.drawFastHLine(
        area.left, GRAPH_BOTTOM, area.right - area.left + 1, BLACK
    );
    display.drawFastHLine(
        area.left, GRAPH_BOTTOM - 1, area.right - area.left + 1, BLACK
    );

    // Podzialka osi X: znaczniki co 2 godziny, pod osia pozioma.
    // Zakres i polozenie znacznikow odpowiadaja wykresowi z telefonu.
    const int axisLeft = area.left + 2;
    const int axisRight = area.right - 2;
    for (int hour = 0; hour <= 24; hour += 2) {
        const int x = axisRight -
            hour * (axisRight - axisLeft) / 24;
        // Grubsze znaczniki: 3 px szerokosci i 9 px wysokosci.
        for (int tickY = GRAPH_BOTTOM + 1;
             tickY <= GRAPH_BOTTOM + 9; ++tickY) {
            display.drawFastHLine(x - 1, tickY, 3, BLACK);
        }
    }

    // Os X obejmuje zawsze ostatnie 24 godziny wzgledem aktualnego RTC.
    // Przerwy bez pomiarow pozostaja puste.
    const int plotLeft = axisLeft;
    const int plotRight = axisRight;

    for (int i = 0; i < count; ++i) {
        const int64_t delta =
            currentTimestamp - data.historyTimestamp[i];

        // Pomiar z przyszlosci lub starszy niz 24 godziny.
        if (delta < 0 || delta >= 86400LL) continue;

        const float value = temperature
            ? data.tempHistory[i]
            : data.humHistory[i];

        if (!isValidGraphValue(value, !temperature)) continue;

        const int x = plotRight - static_cast<int>(
            (static_cast<int64_t>(delta) * (plotRight - plotLeft)) / 86400LL
        );
        const int y = valueToY(value, scaledArea);

        // Punkt pomiarowy 5 x 5 pikseli z obcietymi naroznikami.
        display.drawFastHLine(x - 1, y - 2, 3, BLACK);
        display.drawFastHLine(x - 2, y - 1, 5, BLACK);
        display.drawFastHLine(x - 2, y,     5, BLACK);
        display.drawFastHLine(x - 2, y + 1, 5, BLACK);
        display.drawFastHLine(x - 1, y + 2, 3, BLACK);
    }
}

} // namespace

void initGraphManager() {
    // Skale sa wyznaczane dynamicznie z pomiarow z ostatnich 24 godzin.
}

void drawGraph(Inkplate& display, const WeatherData& data) {
    int count = data.historyCount;

    if (count < 0) count = 0;
    if (count > MAX_HISTORY_COUNT) {
        count = MAX_HISTORY_COUNT;
    }

    if (count <= 0) return;

    uint32_t unixTimestamp = 0;

    if (!getUtcTimestamp(display, unixTimestamp)) {
        Serial.println("GraphManager - nie mozna odczytac czasu RTC");
        return;
    }

    const int64_t currentTimestamp =
        static_cast<int64_t>(unixTimestamp) -
        UNIX_TO_2000_SECONDS;

    drawOneGraph(
        display,
        data,
        temperatureGraph,
        count,
        true,
        currentTimestamp
    );

    drawOneGraph(
        display,
        data,
        humidityGraph,
        count,
        false,
        currentTimestamp
    );
}
