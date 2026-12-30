#include "DisplayManager.h"
#include "GraphManager.h"
#include "../Config/config.h"
#include <Arduino.h>
#include <time.h>
#include <math.h>

// Dane historii wykresow przekazywane z Clock.ino.
static WeatherData displayWeatherData;
static bool displayWeatherDataAvailable = false;
static bool analogDisplayMode = false;
static bool networkApIconActive = false;
static bool networkStaIconActive = false;

// Piktogramy AP i STA (32x32 px, 1-bit).
static const uint8_t apIconBitmap[] PROGMEM = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x0F, 0xF0, 0x00,
  0x00, 0x3F, 0xFE, 0x00, 0x00, 0xFC, 0x1F, 0x00,
  0x01, 0xE0, 0x07, 0xC0, 0x03, 0x80, 0x01, 0xE0,
  0x07, 0x07, 0xF0, 0xF0, 0x0E, 0x1F, 0xF8, 0x70,
  0x0E, 0x3C, 0x3E, 0x38, 0x1C, 0x70, 0x0F, 0x18,
  0x18, 0xE0, 0x07, 0x1C, 0x18, 0xE3, 0xC3, 0x9C,
  0x38, 0xC7, 0xE3, 0x8C, 0x39, 0xC7, 0xF1, 0x8C,
  0x39, 0xCF, 0xF1, 0x8C, 0x39, 0xCF, 0xF1, 0x8C,
  0x39, 0xC7, 0xF1, 0x8C, 0x38, 0xC3, 0xE3, 0x8C,
  0x18, 0xE0, 0x03, 0x1C, 0x1C, 0x71, 0x87, 0x18,
  0x1C, 0x71, 0xCE, 0x38, 0x0E, 0x03, 0xC0, 0x38,
  0x07, 0x03, 0xC0, 0x70, 0x07, 0x03, 0xC0, 0xE0,
  0x03, 0x03, 0xE0, 0x40, 0x00, 0x03, 0xE0, 0x00,
  0x00, 0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t staIconBitmap[] PROGMEM = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x07, 0x80, 0x00, 0x00, 0x7F, 0xF8, 0x00,
  0x01, 0xFF, 0xFF, 0x00, 0x07, 0xF0, 0x1F, 0x80,
  0x0F, 0x80, 0x03, 0xE0, 0x1E, 0x0F, 0xC0, 0xF0,
  0x38, 0x7F, 0xF8, 0x70, 0x30, 0xFF, 0xFE, 0x30,
  0x03, 0xE0, 0x1F, 0x00, 0x07, 0x80, 0x07, 0x80,
  0x07, 0x0F, 0xC3, 0x80, 0x00, 0x3F, 0xF0, 0x00,
  0x00, 0x7F, 0xF8, 0x00, 0x00, 0x70, 0x1C, 0x00,
  0x00, 0x60, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x07, 0x80, 0x00, 0x00, 0x07, 0xC0, 0x00,
  0x00, 0x0F, 0xC0, 0x00, 0x00, 0x07, 0xC0, 0x00,
  0x00, 0x03, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

// Rysuj ikony zawsze w tych samych miejscach; nieaktywna ikona jest biala.
static void drawNetworkStatusIcons(Inkplate& d) {
  d.drawBitmap(1160, 680, apIconBitmap, 32, 32,
               networkApIconActive ? BLACK : WHITE);
  d.drawBitmap(1200, 680, staIconBitmap, 32, 32,
               networkStaIconActive ? BLACK : WHITE);
}


// ==========================================
// NAZWY MIESIĘCY I DNI TYGODNIA
// ==========================================

static const char* months[] = {
  "stycznia", "lutego", "marca", "kwietnia",
  "maja", "czerwca", "lipca", "sierpnia",
  "września", "października", "listopada",
  "grudnia"
};

static const char* weekdays[] = {
  "niedziela", "poniedziałek", "wtorek",
  "środa", "czwartek", "piątek", "sobota"
};

// ==========================================
// WYLICZANIE DNIA TYGODNIA
// ==========================================

static uint8_t calculateWeekday(
  uint16_t year,
  uint8_t month,
  uint8_t day) {
  static const uint8_t offsets[] = {
    0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4
  };

  if (month < 1 || month > 12) {
    return 0;
  }

  uint16_t y = year;

  if (month < 3) {
    y--;
  }

  return (
           y + y / 4 - y / 100 + y / 400
           + offsets[month - 1] + day)
         % 7;
}

// ==========================================
// RYSOWANIE TEKSTU Z POLSKIMI ZNAKAMI
// ==========================================

enum PolishMark : uint8_t {
  MARK_NONE,
  MARK_ACUTE,
  MARK_DOT,
  MARK_OGONEK,
  MARK_STROKE
};

static uint16_t nextUtf8CodePoint(const char*& p) {
  uint8_t c = static_cast<uint8_t>(*p++);

  if (c < 0x80) {
    return c;
  }

  if ((c & 0xE0) == 0xC0) {
    uint8_t c2 = static_cast<uint8_t>(*p++);
    return ((c & 0x1F) << 6) | (c2 & 0x3F);
  }

  if ((c & 0xF0) == 0xE0) {
    uint8_t c2 = static_cast<uint8_t>(*p++);
    uint8_t c3 = static_cast<uint8_t>(*p++);

    return ((c & 0x0F) << 12)
           | ((c2 & 0x3F) << 6)
           | (c3 & 0x3F);
  }

  return '?';
}

static void mapPolishCharacter(
  uint16_t codePoint,
  char& base,
  PolishMark& mark) {
  base = '?';
  mark = MARK_NONE;

  switch (codePoint) {
    case 0x0105:
      base = 'a';
      mark = MARK_OGONEK;
      break;
    case 0x0104:
      base = 'A';
      mark = MARK_OGONEK;
      break;
    case 0x0107:
      base = 'c';
      mark = MARK_ACUTE;
      break;
    case 0x0106:
      base = 'C';
      mark = MARK_ACUTE;
      break;
    case 0x0119:
      base = 'e';
      mark = MARK_OGONEK;
      break;
    case 0x0118:
      base = 'E';
      mark = MARK_OGONEK;
      break;
    case 0x0142:
      base = 'l';
      mark = MARK_STROKE;
      break;
    case 0x0141:
      base = 'L';
      mark = MARK_STROKE;
      break;
    case 0x0144:
      base = 'n';
      mark = MARK_ACUTE;
      break;
    case 0x0143:
      base = 'N';
      mark = MARK_ACUTE;
      break;
    case 0x00F3:
      base = 'o';
      mark = MARK_ACUTE;
      break;
    case 0x00D3:
      base = 'O';
      mark = MARK_ACUTE;
      break;
    case 0x015B:
      base = 's';
      mark = MARK_ACUTE;
      break;
    case 0x015A:
      base = 'S';
      mark = MARK_ACUTE;
      break;
    case 0x017A:
      base = 'z';
      mark = MARK_ACUTE;
      break;
    case 0x0179:
      base = 'Z';
      mark = MARK_ACUTE;
      break;
    case 0x017C:
      base = 'z';
      mark = MARK_DOT;
      break;
    case 0x017B:
      base = 'Z';
      mark = MARK_DOT;
      break;

    default:
      if (codePoint < 0x80) {
        base = static_cast<char>(codePoint);
      }
      break;
  }
}

static void drawThickLine(
  Inkplate& display,
  int x1,
  int y1,
  int x2,
  int y2,
  int thickness) {
  if (thickness < 1) thickness = 1;

  for (int i = 0; i < thickness; i++) {
    int offset = i - thickness / 2;

    display.drawLine(
      x1,
      y1 + offset,
      x2,
      y2 + offset,
      BLACK);
  }
}

static void drawThickRadialTick(
  Inkplate& display,
  int x1,
  int y1,
  int x2,
  int y2,
  int thickness) {
  if (thickness < 1) thickness = 1;

  const float dx = static_cast<float>(x2 - x1);
  const float dy = static_cast<float>(y2 - y1);
  const float length = sqrtf(dx * dx + dy * dy);

  if (length < 1.0f) return;

  for (int i = 0; i < thickness; ++i) {
    const int offset = i - thickness / 2;

    const int offsetX = static_cast<int>(
      lroundf((-dy / length) * offset));

    const int offsetY = static_cast<int>(
      lroundf((dx / length) * offset));

    display.drawLine(
      x1 + offsetX,
      y1 + offsetY,
      x2 + offsetX,
      y2 + offsetY,
      BLACK);
  }
}

// ==========================================
// RYSOWANIE POLSKICH ZNAKÓW
// ==========================================

static void drawPolishMark(
  Inkplate& display,
  int x,
  int y,
  uint8_t textSize,
  PolishMark mark) {
  int s = textSize;
  if (s < 1) s = 1;

  int thick = s * 2;

  switch (mark) {
    case MARK_ACUTE:
      drawThickLine(
        display,
        x + 2 * s, y + 2 * s,
        x + 4 * s, y - s,
        thick);
      break;

    case MARK_DOT:
      display.fillCircle(
        x + 2 * s,
        y - s,
        s,
        BLACK);
      break;

    case MARK_OGONEK:
      drawThickLine(
        display,
        x + 3 * s, y + 5 * s,
        x + 4 * s, y + 6 * s,
        thick);

      drawThickLine(
        display,
        x + 4 * s, y + 6 * s,
        x + 4 * s, y + 8 * s,
        thick);
      break;

    case MARK_STROKE:
      drawThickLine(
        display,
        x + s, y + 4 * s,
        x + 4 * s, y + s,
        thick);
      break;

    case MARK_NONE:
    default:
      break;
  }
}

static int countUtf8Characters(const char* text) {
  int count = 0;
  const char* p = text;

  while (*p) {
    nextUtf8CodePoint(p);
    count++;
  }

  return count;
}

static void drawPolishTextAt(
  Inkplate& display,
  const char* text,
  int x,
  int y,
  uint8_t textSize) {
  display.setFont(nullptr);
  display.setTextColor(BLACK);
  display.setTextSize(textSize);

  const char* p = text;
  int cursorX = x;

  while (*p) {
    uint16_t codePoint = nextUtf8CodePoint(p);

    char base;
    PolishMark mark;

    mapPolishCharacter(codePoint, base, mark);

    display.setCursor(cursorX, y);
    display.write(static_cast<uint8_t>(base));

    drawPolishMark(
      display,
      cursorX,
      y,
      textSize,
      mark);

    cursorX += 6 * textSize;
  }
}

// ==========================================
// TEKST WYCENTROWANY
// ==========================================

static void drawCenteredText(
  Inkplate& display,
  const char* text,
  int centerX,
  int y,
  uint8_t textSize) {
  int textWidth =
    countUtf8Characters(text) * 6 * textSize;

  int startX = centerX - textWidth / 2;

  drawPolishTextAt(
    display,
    text,
    startX,
    y,
    textSize);
}

// ==========================================
// RYSOWANIE ZAKRESU MIN / AVG / MAX
// AVG pogrubione przez podwójne rysowanie
// ==========================================

static void drawRangeWithBoldAverage(
  Inkplate& display,
  const String& minimum,
  const String& average,
  const String& maximum,
  const char* unit,
  int panelX,
  int panelWidth,
  int y,
  uint8_t textSize) {
  String prefix = minimum + " / ";
  String suffix = " / " + maximum + " " + unit;

  int prefixWidth = prefix.length() * 6 * textSize;
  int averageWidth = average.length() * 6 * textSize;
  int suffixWidth = suffix.length() * 6 * textSize;

  // Dodatkowy piksel na pogrubienie AVG.
  int totalWidth =
    prefixWidth + averageWidth + 1 + suffixWidth;

  int startX = panelX + (panelWidth - totalWidth) / 2;

  display.setTextSize(textSize);

  // MIN i separator.
  display.setCursor(startX, y);
  display.print(prefix);

  // AVG – dwukrotne rysowanie z przesunięciem o 1 piksel.
  int averageX = startX + prefixWidth;

  display.setCursor(averageX, y);
  display.print(average);

  display.setCursor(averageX + 1, y);
  display.print(average);

  // Separator, MAX i jednostka.
  display.setCursor(
    averageX + averageWidth + 1,
    y);
  display.print(suffix);
}

// ==========================================
// CYFRY 7-SEGMENTOWE
// ==========================================

static const uint8_t digitSegments[] = {
  0b00111111,
  0b00000110,
  0b01011011,
  0b01001111,
  0b01100110,
  0b01101101,
  0b01111101,
  0b00000111,
  0b01111111,
  0b01101111
};

static void drawHorizontalSegment(
  Inkplate& display,
  int x1,
  int x2,
  int y,
  int thickness) {
  int radius = thickness / 2;

  if (radius < 1) radius = 1;

  display.fillRect(
    x1,
    y - radius,
    x2 - x1 + 1,
    thickness,
    BLACK);

  display.fillCircle(x1, y, radius, BLACK);
  display.fillCircle(x2, y, radius, BLACK);
}

static void drawVerticalSegment(
  Inkplate& display,
  int x,
  int y1,
  int y2,
  int thickness) {
  int radius = thickness / 2;

  if (radius < 1) radius = 1;

  display.fillRect(
    x - radius,
    y1,
    thickness,
    y2 - y1 + 1,
    BLACK);

  display.fillCircle(x, y1, radius, BLACK);
  display.fillCircle(x, y2, radius, BLACK);
}

// ==========================================
// RYSOWANIE POJEDYNCZEJ CYFRY
// ==========================================

static void drawSevenSegmentDigit(
  Inkplate& display,
  uint8_t digit,
  int x,
  int y,
  int width,
  int height,
  int thickness) {
  if (digit > 9) {
    return;
  }

  uint8_t segments = digitSegments[digit];

  int middleY = y + height / 2;

  int leftX = x + thickness / 2;
  int rightX = x + width - thickness / 2;

  int topY = y + thickness / 2;
  int bottomY = y + height - thickness / 2;

  int horizontalLeft = x + thickness;
  int horizontalRight = x + width - thickness;

  int upperStart = y + thickness;
  int upperEnd = middleY - thickness / 2;

  int lowerStart = middleY + thickness / 2;
  int lowerEnd = y + height - thickness;

  if (segments & 0b00000001) {
    drawHorizontalSegment(
      display, horizontalLeft, horizontalRight,
      topY, thickness);
  }

  if (segments & 0b00000010) {
    drawVerticalSegment(
      display, rightX, upperStart, upperEnd, thickness);
  }

  if (segments & 0b00000100) {
    drawVerticalSegment(
      display, rightX, lowerStart, lowerEnd, thickness);
  }

  if (segments & 0b00001000) {
    drawHorizontalSegment(
      display, horizontalLeft, horizontalRight,
      bottomY, thickness);
  }

  if (segments & 0b00010000) {
    drawVerticalSegment(
      display, leftX, lowerStart, lowerEnd, thickness);
  }

  if (segments & 0b00100000) {
    drawVerticalSegment(
      display, leftX, upperStart, upperEnd, thickness);
  }

  if (segments & 0b01000000) {
    drawHorizontalSegment(
      display, horizontalLeft, horizontalRight,
      middleY, thickness);
  }
}

// ==========================================
// DWUKROPEK
// ==========================================

static void drawColon(
  Inkplate& display,
  int x,
  int y,
  int height,
  int radius) {
  if (radius < 2) radius = 2;

  int centerY = y + height / 2;
  int spacing = height / 4;

  display.fillCircle(
    x, centerY - spacing, radius, BLACK);

  display.fillCircle(
    x, centerY + spacing, radius, BLACK);
}

// ==========================================
// GEOMETRIA ZEGARA
// ==========================================

struct ClockGeometry {
  int digitHeight;
  int digitWidth;
  int gap;
  int colonWidth;
  int thickness;

  int smallHeight;
  int smallWidth;
  int smallGap;
  int smallColonWidth;
  int smallThickness;

  int mainWidth;
  int secondsWidth;
  int totalWidth;

  int startX;
  int mainY;
  int secondsY;
  int secondsX;
};

static ClockGeometry calculateClockGeometry(
  int centerX,
  int centerY,
  int availableWidth) {
  const float digitWidthRatio = 0.56f;
  const float gapRatio = 0.10f;
  const float colonWidthRatio = 0.20f;
  const float secondsScale = 0.48f;

  float totalWidthRatio =
    4.0f * digitWidthRatio
    + 4.0f * gapRatio
    + colonWidthRatio
    + gapRatio
    + secondsScale * (2.0f * digitWidthRatio + 2.0f * gapRatio + colonWidthRatio);

  ClockGeometry g = {};

  g.digitHeight = availableWidth / totalWidthRatio;

  if (g.digitHeight > 240) g.digitHeight = 240;
  if (g.digitHeight < 20) g.digitHeight = 20;

  g.digitWidth = g.digitHeight * digitWidthRatio;
  g.gap = g.digitHeight * gapRatio;
  g.colonWidth = g.digitHeight * colonWidthRatio;
  g.thickness = g.digitHeight * 0.12f;

  if (g.thickness < 3) g.thickness = 3;

  g.smallHeight = g.digitHeight * secondsScale;
  g.smallWidth = g.smallHeight * digitWidthRatio;
  g.smallGap = g.smallHeight * gapRatio;
  g.smallColonWidth = g.smallHeight * colonWidthRatio;
  g.smallThickness = g.thickness * secondsScale;

  if (g.smallThickness < 2) g.smallThickness = 2;

  g.mainWidth =
    4 * g.digitWidth
    + 4 * g.gap
    + g.colonWidth;

  g.secondsWidth =
    2 * g.smallWidth
    + 2 * g.smallGap
    + g.smallColonWidth;

  g.totalWidth = g.mainWidth + g.gap + g.secondsWidth;

  g.startX = centerX - g.totalWidth / 2;
  g.mainY = centerY - g.digitHeight / 2;
  g.secondsY = g.mainY + g.digitHeight - g.smallHeight;
  g.secondsX = g.startX + g.mainWidth + g.gap;

  return g;
}

// ==========================================
// RYSOWANIE GODZIN I MINUT
// ==========================================

static void drawMainTime(
  Inkplate& display,
  const RtcDateTime& dt,
  const ClockGeometry& g) {
  int x = g.startX;

  // GODZINY

  drawSevenSegmentDigit(
    display,
    dt.hour / 10,
    x,
    g.mainY,
    g.digitWidth,
    g.digitHeight,
    g.thickness);

  x += g.digitWidth + g.gap;

  drawSevenSegmentDigit(
    display,
    dt.hour % 10,
    x,
    g.mainY,
    g.digitWidth,
    g.digitHeight,
    g.thickness);

  x += g.digitWidth + g.gap;

  // DWUKROPEK

  drawColon(
    display,
    x + g.colonWidth / 2,
    g.mainY,
    g.digitHeight,
    g.thickness / 2);

  x += g.colonWidth + g.gap;

  // MINUTY

  drawSevenSegmentDigit(
    display,
    dt.minute / 10,
    x,
    g.mainY,
    g.digitWidth,
    g.digitHeight,
    g.thickness);

  x += g.digitWidth + g.gap;

  drawSevenSegmentDigit(
    display,
    dt.minute % 10,
    x,
    g.mainY,
    g.digitWidth,
    g.digitHeight,
    g.thickness);
}

// ==========================================
// RYSOWANIE SEKUND
// ==========================================

static void drawSeconds(
  Inkplate& display,
  const RtcDateTime& dt,
  const ClockGeometry& g) {
  int x = g.secondsX;

  drawColon(
    display,
    x + g.smallColonWidth / 2,
    g.secondsY,
    g.smallHeight,
    g.smallThickness / 2);

  x += g.smallColonWidth + g.smallGap;

  drawSevenSegmentDigit(
    display,
    dt.second / 10,
    x,
    g.secondsY,
    g.smallWidth,
    g.smallHeight,
    g.smallThickness);

  x += g.smallWidth + g.smallGap;

  drawSevenSegmentDigit(
    display,
    dt.second % 10,
    x,
    g.secondsY,
    g.smallWidth,
    g.smallHeight,
    g.smallThickness);
}

// ==========================================
// AKTUALIZACJA SAMYCH SEKUND
// ==========================================

static void drawSecondsOnly(
  Inkplate& display,
  const RtcDateTime& dt,
  const ClockGeometry& g) {
  display.fillRect(
    g.secondsX - 3,
    g.secondsY - 3,
    g.secondsWidth + 6,
    g.smallHeight + 6,
    WHITE);

  drawSeconds(display, dt, g);
}

// ==========================================
// AKTUALIZACJA GODZIN I MINUT
// ==========================================

static void drawMainTimeOnly(
  Inkplate& display,
  const RtcDateTime& dt,
  const ClockGeometry& g) {
  // Czyścimy wyłącznie obszar dużego zegara.
  display.fillRect(
    g.startX - 4,
    g.mainY - 4,
    g.mainWidth + 8,
    g.digitHeight + 8,
    WHITE);

  drawMainTime(display, dt, g);
}

// ==========================================
// DATA I DZIEŃ TYGODNIA
// ==========================================

static void drawDate(
  Inkplate& display,
  const RtcDateTime& dt,
  int centerX,
  int screenHeight) {
  if (dt.month < 1 || dt.month > 12) {
    return;
  }

  uint8_t weekday = calculateWeekday(
    dt.year,
    dt.month,
    dt.day);

  char dateText[80];

  snprintf(
    dateText,
    sizeof(dateText),
    "%s, %02u %s %04u",
    weekdays[weekday],
    dt.day,
    months[dt.month - 1],
    dt.year);

  display.setFont(nullptr);
  display.setTextColor(BLACK);

  drawCenteredText(
    display,
    dateText,
    centerX,
    static_cast<int>(screenHeight * 0.45f),
    4);
}

// ==========================================
// AKTUALIZACJA SAMEJ DATY
// ==========================================

static void drawDateOnly(
  Inkplate& display,
  const RtcDateTime& dt) {
  const int screenWidth = display.width();
  const int screenHeight = display.height();

  const int dividerX =
    static_cast<int>(screenWidth * CLOCK_AREA_RATIO);

  const int clockCenterX = dividerX / 2;

  const int dateY =
    static_cast<int>(screenHeight * 0.45f);

  // Czyścimy pas przeznaczony na datę.
  display.fillRect(
    0,
    dateY - 12,
    dividerX,
    65,
    WHITE);

  drawDate(
    display,
    dt,
    clockCenterX,
    screenHeight);
}

// ==========================================
// PANEL TEMPERATURY I WILGOTNOŚCI
// ==========================================

static void drawWeatherPlaceholder(
  Inkplate& display,
  int panelX,
  int screenWidth,
  int screenHeight,
  const WeatherData& data) {
  display.setFont(nullptr);
  display.setTextColor(BLACK);

  const int rightMargin = 30;
  const int panelWidth = screenWidth - panelX - rightMargin;
  const int panelTop = static_cast<int>(screenHeight * 0.12f);
  const int separatorY = 305;
  const int textX = panelX + 8;
  const int lineX = panelX;
  const int lineWidth = panelWidth - 8;

  // TEMPERATURA

  // Tytuł wyśrodkowany w prawej strefie i przesunięty wyżej
  // o około wysokość poprzedniego napisu.
  const char* temperatureTitle = "TEMPERATURA";
  const int titleSize = 4;
  const int titleWidth = 6 * titleSize * 11;
  display.setTextSize(titleSize);
  display.setCursor(
    panelX + (panelWidth - titleWidth) / 2,
    panelTop - 32);
  display.print(temperatureTitle);

  // Bieżąca temperatura – większy, wyśrodkowany napis.
  String temperatureText;
  if (data.measurementValid) {
    temperatureText = String(data.temperature, 1);
  } else {
    temperatureText = "--.-";
  }

  // Wartość i jednostka mają ten sam, duży rozmiar czcionki.
  const int temperatureTextSize = 8;
  const int unitTextSize = 8;
  const int unitTextWidth = 2 * 6 * unitTextSize;
  const int temperatureTextWidth =
    temperatureText.length() * 6 * temperatureTextSize;
  const int completeTemperatureWidth =
    temperatureTextWidth + unitTextWidth;
  const int temperatureStartX =
    panelX + (panelWidth - completeTemperatureWidth) / 2;
  const int temperatureY = panelTop + 60;

  display.setTextSize(temperatureTextSize);
  display.setCursor(temperatureStartX, temperatureY);
  display.print(temperatureText);

  display.setTextSize(unitTextSize);
  display.setCursor(
    temperatureStartX + temperatureTextWidth,
    temperatureY);
  display.print(" C");

  // MIN / AVG / MAX w jednym wierszu, z jednostką na końcu.
  // Mniejszy rozmiar czcionki pozwala zmieścić trzy wartości
  // w szerokości prawego panelu.
  String temperatureMinText = "--.-";
  String temperatureAverageText = "--.-";
  String temperatureMaxText = "--.-";
  if (data.tempStatisticsValid) {
    temperatureMinText = String(data.tempMin, 1);
    temperatureAverageText = String(data.tempAverage, 1);
    temperatureMaxText = String(data.tempMax, 1);
  }

  const int rangeTextSize = 3;

  drawRangeWithBoldAverage(
    display,
    temperatureMinText,
    temperatureAverageText,
    temperatureMaxText,
    "C",
    panelX,
    panelWidth,
    panelTop + 155,
    rangeTextSize);
  // SEPARATOR

  display.drawFastHLine(
    lineX,
    separatorY+40,
    lineWidth,
    BLACK);

  // WILGOTNOŚĆ – układ analogiczny do panelu temperatury.
  // Tytuł wyśrodkowany w dolnej części prawej strefy.
  const int humidityCenterX = panelX + panelWidth / 2;
  drawCenteredText(
    display,
    "WILGOTNOŚĆ",
    humidityCenterX,
    separatorY + 100,
    4);

  // Bieżąca wilgotność i jednostka w tej samej, dużej czcionce.
  String humidityText;
  if (data.measurementValid) {
    humidityText = String(data.humidity, 1);
  } else {
    humidityText = "--.-";
  }

  const int humidityTextSize = 8;
  const int humidityUnitWidth = 2 * 6 * humidityTextSize;
  const int humidityValueWidth = humidityText.length() * 6 * humidityTextSize;
  const int humidityCompleteWidth = humidityValueWidth + humidityUnitWidth;
  const int humidityStartX = panelX + (panelWidth - humidityCompleteWidth) / 2;
  const int humidityY = separatorY + 180;

  display.setTextSize(humidityTextSize);
  display.setCursor(humidityStartX, humidityY);
  display.print(humidityText);
  display.setCursor(humidityStartX + humidityValueWidth, humidityY);
  display.print(" %");

  // MIN / AVG / MAX w jednym wierszu, z jednostką na końcu.
  String humidityMinText = "--.-";
  String humidityAverageText = "--.-";
  String humidityMaxText = "--.-";
  if (data.humStatisticsValid) {
    humidityMinText = String(data.humMin, 1);
    humidityAverageText = String(data.humAverage, 1);
    humidityMaxText = String(data.humMax, 1);
  }

  const int humidityRangeTextSize = 3;

  drawRangeWithBoldAverage(
    display,
    humidityMinText,
    humidityAverageText,
    humidityMaxText,
    "%",
    panelX,
    panelWidth,
    separatorY + 285,
    humidityRangeTextSize);
}

// ==========================================
// GEOMETRIA OBSZARU ZEGARA
// ==========================================

static ClockGeometry getCurrentClockGeometry(
  Inkplate& display) {
  const int screenWidth = display.width();
  const int screenHeight = display.height();

  const int dividerX =
    static_cast<int>(screenWidth * CLOCK_AREA_RATIO);

  const int clockCenterX = dividerX / 2;

  const int clockCenterY =
    static_cast<int>(screenHeight * 0.22f);

  const int availableWidth = dividerX - 60;

  return calculateClockGeometry(
    clockCenterX,
    clockCenterY,
    availableWidth);
}

// ==========================================
// PRZYGOTOWANIE OBRAZU CAŁEGO EKRANU
// ==========================================

static void renderClockScreen(
  Inkplate& display,
  const RtcDateTime& dateTime) {
  const int screenWidth = display.width();
  const int screenHeight = display.height();

  const int dividerX =
    static_cast<int>(screenWidth * CLOCK_AREA_RATIO);

  const int clockCenterX = dividerX / 2;

  const int clockCenterY =
    static_cast<int>(screenHeight * 0.22f);

  const int availableWidth = dividerX - 60;

  const int panelX = dividerX + 24;

  display.clearDisplay();
  display.setFont(nullptr);
  display.setTextColor(BLACK);

// Na razie nie rysuj separatora pionowego
//  display.drawFastVLine(
//    dividerX,
//    24,
//    screenHeight - 48,
//    BLACK);

  ClockGeometry g = calculateClockGeometry(
    clockCenterX,
    clockCenterY,
    availableWidth);

  drawMainTime(display, dateTime, g);
  drawSeconds(display, dateTime, g);

  drawDate(
    display,
    dateTime,
    clockCenterX,
    screenHeight);

  if (displayWeatherDataAvailable) {
    drawGraph(display, displayWeatherData);
  }

  drawWeatherPlaceholder(
    display,
    panelX,
    screenWidth,
    screenHeight,
    displayWeatherData);

  // Stan połączeń AP/STA – pozycje ikon są stałe w obu widokach.
  drawNetworkStatusIcons(display);
}

// ==========================================
// KONWERSJA UTC NA CZAS LOKALNY
// ==========================================

static int64_t daysFromCivil(
  int year,
  unsigned month,
  unsigned day) {
  year -= month <= 2;

  const int era =
    (year >= 0 ? year : year - 399) / 400;

  const unsigned yearOfEra =
    static_cast<unsigned>(year - era * 400);

  const unsigned dayOfYear =
    (153 * (month + (month > 2 ? -3 : 9)) + 2)
      / 5
    + day - 1;

  const unsigned dayOfEra =
    yearOfEra * 365
    + yearOfEra / 4
    - yearOfEra / 100
    + dayOfYear;

  return static_cast<int64_t>(era) * 146097
         + static_cast<int64_t>(dayOfEra)
         - 719468;
}

static bool convertUtcToLocal(
  const RtcDateTime& utc,
  RtcDateTime& local) {
  if (
    utc.month < 1 || utc.month > 12 || utc.day < 1 || utc.day > 31 || utc.hour > 23 || utc.minute > 59 || utc.second > 59) {
    return false;
  }

  int64_t days = daysFromCivil(
    utc.year,
    utc.month,
    utc.day);

  int64_t timestamp =
    days * 86400
    + utc.hour * 3600
    + utc.minute * 60
    + utc.second;

  time_t epoch = static_cast<time_t>(timestamp);

  struct tm localTime;

  if (localtime_r(&epoch, &localTime) == nullptr) {
    return false;
  }

  local.year = localTime.tm_year + 1900;
  local.month = localTime.tm_mon + 1;
  local.day = localTime.tm_mday;

  local.hour = localTime.tm_hour;
  local.minute = localTime.tm_min;
  local.second = localTime.tm_sec;

  return true;
}

// ==========================================
// STAN MODUŁU
// ==========================================

static const unsigned long FULL_REFRESH_INTERVAL = 300000UL;

static uint8_t lastRenderedSecond = 255;
static uint8_t lastRenderedMinute = 255;
static uint8_t lastRenderedHour = 255;

static uint8_t lastRenderedDay = 255;
static uint8_t lastRenderedMonth = 255;
static uint16_t lastRenderedYear = 0;

static unsigned long lastFullRefreshMillis = 0;

// ==========================================
// ZAPAMIĘTANIE WYŚWIETLONEGO CZASU
// ==========================================

static void rememberDisplayedTime(
  const RtcDateTime& dt) {
  lastRenderedSecond = dt.second;
  lastRenderedMinute = dt.minute;
  lastRenderedHour = dt.hour;

  lastRenderedDay = dt.day;
  lastRenderedMonth = dt.month;
  lastRenderedYear = dt.year;
}

// ==========================================
// INICJALIZACJA
// ==========================================

static void renderAnalogClock(Inkplate& d, const RtcDateTime& dt, const WeatherData& data);

void setDisplayWeatherData(const WeatherData& data) {
  displayWeatherData = data;
  displayWeatherDataAvailable = true;
}

void setAnalogDisplayMode(bool enabled) {
  analogDisplayMode = enabled;
}

void setNetworkIconStates(bool apClientConnected, bool staConnected) {
  networkApIconActive = apClientConnected;
  networkStaIconActive = staConnected;
}

void initDisplayManager() {
  initGraphManager();
  Serial.println("DisplayManager initialized");
}

// ==========================================
// RYSOWANIE CAŁEGO EKRANU
// ==========================================

static void drawClockScreenLocal(
  Inkplate& display,
  const RtcDateTime& dateTime) {
  display.setFullUpdateThreshold(0);

  if (analogDisplayMode) {
    display.clearDisplay();
    if (displayWeatherDataAvailable) {
      renderAnalogClock(display, dateTime, displayWeatherData);
    } else {
      renderAnalogClock(display, dateTime, WeatherData{});
    }
  } else {
    renderClockScreen(display, dateTime);
  }

  // Pełne odświeżenie usuwa pozostałości poprzedniego widoku.
  display.display();

  rememberDisplayedTime(dateTime);

  lastFullRefreshMillis = millis();
}

void drawClockScreen(
  Inkplate& display,
  const RtcDateTime& utcDateTime) {
  RtcDateTime localDateTime;

  if (!convertUtcToLocal(utcDateTime, localDateTime)) {
    Serial.println("ERROR: UTC to local time conversion failed");
    return;
  }

  drawClockScreenLocal(display, localDateTime);
}

// ==========================================
// AKTUALIZACJA EKRANU
// ==========================================

static void updateClockDisplayLocal(
  Inkplate& display,
  const RtcDateTime& dateTime) {
  if (analogDisplayMode) {
    display.clearDisplay();
    if (displayWeatherDataAvailable) {
      renderAnalogClock(display, dateTime, displayWeatherData);
    } else {
      renderAnalogClock(display, dateTime, WeatherData{});
    }
    display.partialUpdate();
    rememberDisplayedTime(dateTime);
    return;
  }

  unsigned long currentMillis = millis();

  // --------------------------------------
  // PEŁNE ODŚWIEŻENIE CO 5 MINUT
  // --------------------------------------

  if (
    currentMillis - lastFullRefreshMillis
    >= FULL_REFRESH_INTERVAL) {
    renderClockScreen(display, dateTime);

    display.display();

    rememberDisplayedTime(dateTime);

    lastFullRefreshMillis = currentMillis;

    return;
  }

  // --------------------------------------
  // SPRAWDZENIE ZMIAN CZASU
  // --------------------------------------

  bool secondChanged =
    dateTime.second != lastRenderedSecond;

  bool minuteChanged =
    dateTime.minute != lastRenderedMinute;

  bool hourChanged =
    dateTime.hour != lastRenderedHour;

  bool dateChanged =
    dateTime.day != lastRenderedDay
    || dateTime.month != lastRenderedMonth
    || dateTime.year != lastRenderedYear;

  if (
    !secondChanged
    && !minuteChanged
    && !hourChanged
    && !dateChanged) {
    return;
  }

  ClockGeometry g = getCurrentClockGeometry(display);

  if (hourChanged || minuteChanged) {
    drawMainTimeOnly(display, dateTime, g);
  }

  if (secondChanged) {
    drawSecondsOnly(display, dateTime, g);
  }

  if (dateChanged) {
    drawDateOnly(display, dateTime);
  }

  display.partialUpdate();

  rememberDisplayedTime(dateTime);
}

void updateClockDisplay(
  Inkplate& display,
  const RtcDateTime& utcDateTime) {
  RtcDateTime localDateTime;

  if (!convertUtcToLocal(utcDateTime, localDateTime)) {
    Serial.println("ERROR: UTC to local time conversion failed");
    return;
  }

  updateClockDisplayLocal(display, localDateTime);
}

// ==========================================
// ALTERNATYWNY WIDOK ANALOGOWY
// ==========================================

static void drawArc(Inkplate& d, int cx, int cy, int radius, int startDeg, int endDeg, int thickness) {
  for (int t = 0; t < thickness; ++t) {
    int r = radius - t;
    int px = cx + (int)lround(r * cos(startDeg * PI / 180.0));
    int py = cy + (int)lround(r * sin(startDeg * PI / 180.0));
    for (int a = startDeg + 3; a <= endDeg; a += 3) {
      int x = cx + (int)lround(r * cos(a * PI / 180.0));
      int y = cy + (int)lround(r * sin(a * PI / 180.0));
      d.drawLine(px, py, x, y, BLACK);
      px = x;
      py = y;
    }
    int x = cx + (int)lround(r * cos(endDeg * PI / 180.0));
    int y = cy + (int)lround(r * sin(endDeg * PI / 180.0));
    d.drawLine(px, py, x, y, BLACK);
  }
}

static void drawGauge(Inkplate& d, int cx, int cy, int radius, float value, float minValue, float maxValue, const char* title, const char* unit) {
  // Łuk 240°: od godziny 8 przez górę do godziny 4.
  drawArc(d, cx, cy, radius, 150, 390, 5);

  // Podziałka z wartościami na skali (łącznie z końcami zakresu).
  d.setFont(nullptr);
  d.setTextColor(BLACK);
  d.setTextSize(3);
  int divisions = (int)lround((maxValue - minValue) / 10.0f);
  if (divisions < 1) divisions = 1;
  for (int i = 0; i <= divisions; ++i) {
    const float fraction = (float)i / (float)divisions;
    const float angle = (150.0f + 240.0f * fraction) * PI / 180.0f;
    const int tickInner = radius - 16;
    const int tickOuter = radius - 4;
    const int x1 = cx + (int)lround(tickInner * cos(angle));
    const int y1 = cy + (int)lround(tickInner * sin(angle));
    const int x2 = cx + (int)lround(tickOuter * cos(angle));
    const int y2 = cy + (int)lround(tickOuter * sin(angle));
    d.drawLine(x1, y1, x2, y2, BLACK);

    char scaleText[12];
    const float scaleValue = minValue + (maxValue - minValue) * fraction;
    snprintf(scaleText, sizeof(scaleText), "%.0f", scaleValue);
    int16_t bx, by;
    uint16_t bw, bh;
    d.getTextBounds(scaleText, 0, 0, &bx, &by, &bw, &bh);
    const int labelRadius = radius + 20;
    const int labelX = cx + (int)lround(labelRadius * cos(angle)) - (int)bw / 2;
    const int labelY = cy + (int)lround(labelRadius * sin(angle)) - (int)bh / 2;
    d.setCursor(labelX, labelY);
    d.print(scaleText);
    d.setCursor(labelX + 1, labelY);
    d.print(scaleText);
  }

  // Wskazówka aktualnego pomiaru.
  if (isfinite(value) && maxValue > minValue) {
    float fraction = (value - minValue) / (maxValue - minValue);
    if (fraction < 0.0f) fraction = 0.0f;
    if (fraction > 1.0f) fraction = 1.0f;
    const float angle = (150.0f + 240.0f * fraction) * PI / 180.0f;
    const int needleX = cx + (int)lround((radius - 24) * cos(angle));
    const int needleY = cy + (int)lround((radius - 24) * sin(angle));
    drawThickLine(d, cx, cy, needleX, needleY, 7);
    d.fillCircle(cx, cy, 6, BLACK);
  }

  // Nazwa licznika na dolnej krawędzi łuku.
  d.setTextSize(4);
  int16_t bx, by;
  uint16_t bw, bh;
  d.getTextBounds(title, 0, 0, &bx, &by, &bw, &bh);
  d.setCursor(cx - (int)bw / 2, cy + radius - 75);
  d.print(title);

  // Bieżący odczyt pod licznikiem: większy i pogrubiony przez
  // podwójne rysowanie z przesunięciem jednego piksela.
  char valueText[24];
  if (isfinite(value)) snprintf(valueText, sizeof(valueText), "%.1f %s", value, unit);
  else snprintf(valueText, sizeof(valueText), "--.- %s", unit);
  d.setTextSize(4);
  d.getTextBounds(valueText, 0, 0, &bx, &by, &bw, &bh);
  const int valueX = cx - (int)bw / 2;
  const int valueY = cy + radius - 25;
  d.setCursor(valueX, valueY - 1);
  d.print(valueText);
  d.setCursor(valueX - 1, valueY);
  d.print(valueText);
  d.setCursor(valueX, valueY);
  d.print(valueText);
  d.setCursor(valueX + 1, valueY);
  d.print(valueText);
  d.setCursor(valueX, valueY + 1);
  d.print(valueText);
}

static void drawGaugeStatistics(
  Inkplate& d,
  int x,
  int y,
  float maximum,
  float average,
  float minimum,
  bool valid,
  const char* unit) {

  char maxText[24];
  char avgText[24];
  char minText[24];

  if (valid) {
    snprintf(maxText, sizeof(maxText), "%.1f %s", maximum, unit);
    snprintf(avgText, sizeof(avgText), " %.1f %s", average, unit);
    snprintf(minText, sizeof(minText), "  %.1f %s", minimum, unit);
  } else {
    snprintf(maxText, sizeof(maxText), "MAX");
    snprintf(avgText, sizeof(avgText), "AVG");
    snprintf(minText, sizeof(minText), "MIN");
  }

  d.setFont(nullptr);
  d.setTextColor(BLACK);
  d.setTextSize(3);

  d.setCursor(x, y);
  d.print(maxText);

  d.setCursor(x-1, y + 35);
  d.print(avgText);
  d.setCursor(x, y + 35);
  d.print(avgText);
  d.setCursor(x+1, y + 35);
  d.print(avgText);

  d.setCursor(x, y + 70);
  d.print(minText);
}

static void renderAnalogClock(Inkplate& d, const RtcDateTime& dt, const WeatherData& data) {
  d.clearDisplay();
  d.setFont(nullptr);
  d.setTextColor(BLACK);
  const int cx = 335, cy = 310, r = 270;
  // Grubszy obrys tarczy, dopasowany wizualnie do obrysów małych liczników.
  for (int outline = 0; outline < 6; ++outline) {
    d.drawCircle(cx, cy, r - outline, BLACK);
  }
  for (int i = 0; i < 12; ++i) {
    const float a = (i * 30 - 90) * PI / 180.0f;
    const int x1 = cx + (int)lround((r - 18) * cos(a));
    const int y1 = cy + (int)lround((r - 18) * sin(a));
    const int x2 = cx + (int)lround((r - 36) * cos(a));
    const int y2 = cy + (int)lround((r - 36) * sin(a));

    drawThickRadialTick(d, x1, y1, x2, y2, 4);

    // Cyfry godzinowe, pogrubione przez podwójne rysowanie.
    char hourLabel[3];
    snprintf(hourLabel, sizeof(hourLabel), "%d", (i == 0) ? 12 : i);
    d.setTextSize(3);
    int16_t tbx, tby;
    uint16_t tbw, tbh;
    d.getTextBounds(hourLabel, 0, 0, &tbx, &tby, &tbw, &tbh);
    const int numberRadius = r - 82;
    const int numberX = cx + (int)lround(numberRadius * cos(a)) - (int)tbw / 2;
    const int numberY = cy + (int)lround(numberRadius * sin(a)) - (int)tbh / 2;
    d.setCursor(numberX, numberY);
    d.print(hourLabel);
    d.setCursor(numberX + 1, numberY);
    d.print(hourLabel);
  }
  float hourA = ((dt.hour % 12) + dt.minute / 60.0f + dt.second / 3600.0f) * 30.0f - 90.0f;
  float minuteA = (dt.minute + dt.second / 60.0f) * 6.0f - 90.0f;
  float secondA = dt.second * 6.0f - 90.0f;
  int hx = cx + (int)lround((r * 0.50f) * cos(hourA * PI / 180.0f));
  int hy = cy + (int)lround((r * 0.50f) * sin(hourA * PI / 180.0f));
  int mx = cx + (int)lround((r * 0.76f) * cos(minuteA * PI / 180.0f));
  int my = cy + (int)lround((r * 0.76f) * sin(minuteA * PI / 180.0f));
  int sx = cx + (int)lround((r * 0.86f) * cos(secondA * PI / 180.0f));
  int sy = cy + (int)lround((r * 0.86f) * sin(secondA * PI / 180.0f));
  // Wskazowka godzinowa: grubosc prowadzona prostopadle do jej osi,
  // aby pozostawala jednakowa rowniez przy pionowym ustawieniu (12/6).
  drawThickRadialTick(d, cx, cy, hx, hy, 15);
  // Wskazowka minutowa: grubosc prowadzona prostopadle do jej osi,
  // aby pozostawala jednakowa rowniez przy pionowym ustawieniu (12/6).
  drawThickRadialTick(d, cx, cy, mx, my, 7);
  drawThickLine(d, cx, cy, sx, sy, 2);
  d.drawCircle(cx, cy, 11, BLACK);
  d.fillCircle(cx, cy, 6, BLACK);
  d.setTextSize(5);
  char timeText[8];
  snprintf(timeText, sizeof(timeText), "%02u:%02u", dt.hour, dt.minute);
  int16_t x1, y1;
  uint16_t tw, th;
  d.getTextBounds(timeText, 0, 0, &x1, &y1, &tw, &th);

  const int timeX = cx - (int)tw / 2;
  const int timeY = cy + 75;

  d.setCursor(timeX, timeY-1);
  d.print(timeText);
  d.setCursor(timeX - 1, timeY);
  d.print(timeText);
  d.setCursor(timeX, timeY);
  d.print(timeText);
  d.setCursor(timeX + 1, timeY);
  d.print(timeText);
  d.setCursor(timeX, timeY+1);
  d.print(timeText);

  float temp = NAN, humidity = NAN;
  if (data.measurementValid) {
    temp = data.temperature;
    humidity = data.humidity;
  }

  // Liczniki są wyśrodkowane w prawym panelu; temperatura jest nieco wyżej.
  const int rightPanelCenterX = 900;
  drawGauge(d, rightPanelCenterX, 180, 125, temp, 10.0f, 50.0f, "T", "C");
  drawGauge(d, rightPanelCenterX, 520, 125, humidity, 20.0f, 70.0f, "H", "%");
  
  // Statystyki temperatury – po prawej stronie licznika.
  drawGaugeStatistics(d, 1100, 125, data.tempMax, data.tempAverage, data.tempMin, data.tempStatisticsValid, "C");
  
  // Statystyki wilgotności – po prawej stronie licznika.
  drawGaugeStatistics(d, 1100, 465, data.humMax, data.humAverage, data.humMin, data.humStatisticsValid, "%");

  // Stan połączeń AP/STA – pozycje ikon są stałe w obu widokach.
  drawNetworkStatusIcons(d);


  // Dzień tygodnia i data – dwa wiersze,
  // wyrównane do prawej krawędzi x = 720 px.

  uint8_t weekday = calculateWeekday(
    dt.year,
    dt.month,
    dt.day);

  char dateText[80];

  snprintf(
    dateText,
    sizeof(dateText),
    "%02u %s %04u",
    dt.day,
    months[dt.month - 1],
    dt.year);

  const int rightEdge = 720;
  const int textSize = 4;

  const int weekdayWidth =
    countUtf8Characters(weekdays[weekday]) * 6 * textSize;

  const int dateWidth =
    countUtf8Characters(dateText) * 6 * textSize;

  // Dzień tygodnia – górny wiersz.
  drawPolishTextAt(
    d,
    weekdays[weekday],
    rightEdge - weekdayWidth,
    590,
    textSize);

  // Data – dolny wiersz.
  drawPolishTextAt(
    d,
    dateText,
    rightEdge - dateWidth,
    640,
    textSize);
}

void drawAnalogClockScreen(Inkplate& display, const RtcDateTime& utcDateTime, const WeatherData& data) {
  analogDisplayMode = true;
  setDisplayWeatherData(data);
  display.setFullUpdateThreshold(0);
  display.clearDisplay();
  RtcDateTime localDateTime;
  if (!convertUtcToLocal(utcDateTime, localDateTime)) return;
  renderAnalogClock(display, localDateTime, data);
  display.display();
}

void updateAnalogClockScreen(Inkplate& display, const RtcDateTime& utcDateTime, const WeatherData& data) {
  analogDisplayMode = true;
  setDisplayWeatherData(data);
  display.clearDisplay();
  RtcDateTime localDateTime;
  if (!convertUtcToLocal(utcDateTime, localDateTime)) return;
  renderAnalogClock(display, localDateTime, data);
  display.partialUpdate();
}
