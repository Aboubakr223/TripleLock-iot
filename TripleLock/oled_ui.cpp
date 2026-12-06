#include "oled_ui.h"
#include "triplelock_config.h"
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

static Adafruit_SSD1306 oled(128, 64, &Wire, -1);
static bool ok = false;
static bool powered = true;
static const uint16_t W = SSD1306_WHITE;
static const uint16_t K = SSD1306_BLACK;

bool dispBegin() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  ok = oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  if (ok) {
    oled.clearDisplay();
    oled.setTextWrap(false);
    oled.display();
  }
  return ok;
}

bool dispOk() { return ok; }

void dispSetPower(bool on) {
  if (!ok || on == powered) return;
  oled.ssd1306_command(on ? SSD1306_DISPLAYON : SSD1306_DISPLAYOFF);
  powered = on;
}

// La police par défaut d'Adafruit GFX ne gère pas l'UTF-8 : on retire les accents.
String asciiFold(const String& in) {
  String out;
  for (size_t i = 0; i < in.length(); i++) {
    uint8_t c = (uint8_t)in[i];
    if (c < 0x80) { out += (char)c; continue; }
    if (c == 0xC3 && i + 1 < in.length()) {
      uint8_t d = (uint8_t)in[++i];
      char r = '?';
      if ((d >= 0xA0 && d <= 0xA5)) r = 'a';
      else if (d == 0xA7) r = 'c';
      else if (d >= 0xA8 && d <= 0xAB) r = 'e';
      else if (d >= 0xAC && d <= 0xAF) r = 'i';
      else if (d >= 0xB2 && d <= 0xB6) r = 'o';
      else if (d >= 0xB9 && d <= 0xBC) r = 'u';
      else if (d >= 0x80 && d <= 0x85) r = 'A';
      else if (d == 0x87) r = 'C';
      else if (d >= 0x88 && d <= 0x8B) r = 'E';
      else if (d >= 0x8C && d <= 0x8F) r = 'I';
      else if (d >= 0x92 && d <= 0x96) r = 'O';
      else if (d >= 0x99 && d <= 0x9C) r = 'U';
      out += r;
      continue;
    }
    // autre séquence multi-octets : on saute les octets de continuation
    while (i + 1 < in.length() && (((uint8_t)in[i + 1]) & 0xC0) == 0x80) i++;
    out += '?';
  }
  return out;
}

static String fit(const String& s, size_t maxChars) {
  String a = asciiFold(s);
  if (a.length() <= maxChars) return a;
  return a.substring(0, maxChars - 1) + ".";
}

static void drawStatus(const StatusBar& sb) {
  oled.setTextSize(1);
  oled.setTextColor(W);
  oled.setCursor(0, 4);
  oled.print(sb.clock);

  int16_t x1, y1; uint16_t w, h;
  oled.getTextBounds(sb.mode, 0, 0, &x1, &y1, &w, &h);
  oled.setCursor((128 - w) / 2, 4);
  oled.print(sb.mode);

  int bars = !sb.wifi ? 0 : (sb.rssi > -60 ? 3 : (sb.rssi > -72 ? 2 : 1));
  for (int i = 0; i < 3; i++) {
    int bh = 3 + i * 3;
    int x = 113 + i * 5;
    if (i < bars) oled.fillRect(x, 12 - bh, 3, bh, W);
    else oled.drawRect(x, 12 - bh, 3, bh, W);
  }
  if (!sb.wifi) oled.drawLine(111, 2, 127, 13, W);
  oled.drawFastHLine(0, 15, 128, W);
}

static void drawIcon(Icon ic, int x, int y) {
  switch (ic) {
    case IC_SHIELD:
      oled.drawLine(x + 16, y, x + 30, y + 5, W);
      oled.drawLine(x + 16, y, x + 2, y + 5, W);
      oled.drawLine(x + 2, y + 5, x + 2, y + 16, W);
      oled.drawLine(x + 30, y + 5, x + 30, y + 16, W);
      oled.drawLine(x + 2, y + 16, x + 16, y + 31, W);
      oled.drawLine(x + 30, y + 16, x + 16, y + 31, W);
      oled.fillCircle(x + 16, y + 12, 3, W);
      oled.fillTriangle(x + 16, y + 13, x + 13, y + 22, x + 19, y + 22, W);
      break;
    case IC_FINGER:
      for (int r = 3; r <= 15; r += 3) oled.drawCircleHelper(x + 16, y + 16, r, 0x1 | 0x2, W);
      for (int r = 3; r <= 15; r += 3) {
        oled.drawFastVLine(x + 16 - r, y + 16, 12 - r / 2, W);
        oled.drawFastVLine(x + 16 + r, y + 16, 8 + r / 3, W);
      }
      break;
    case IC_CHECK:
      for (int d = 0; d < 3; d++) {
        oled.drawLine(x + 3, y + 16 + d, x + 12, y + 25 + d, W);
        oled.drawLine(x + 12, y + 25 + d, x + 29, y + 6 + d, W);
      }
      break;
    case IC_CROSS:
      for (int d = -1; d <= 1; d++) {
        oled.drawLine(x + 6 + d, y + 6, x + 26 + d, y + 26, W);
        oled.drawLine(x + 26 + d, y + 6, x + 6 + d, y + 26, W);
      }
      break;
    case IC_WARN:
      oled.drawTriangle(x + 16, y + 1, x + 1, y + 30, x + 31, y + 30, W);
      oled.drawTriangle(x + 16, y + 4, x + 4, y + 28, x + 28, y + 28, W);
      oled.fillRect(x + 15, y + 11, 3, 10, W);
      oled.fillRect(x + 15, y + 23, 3, 3, W);
      break;
    case IC_LOCK:
      oled.drawCircleHelper(x + 16, y + 12, 8, 0x1 | 0x2, W);
      oled.drawCircleHelper(x + 16, y + 12, 7, 0x1 | 0x2, W);
      oled.drawFastVLine(x + 8, y + 12, 4, W);
      oled.drawFastVLine(x + 9, y + 12, 4, W);
      oled.drawFastVLine(x + 23, y + 12, 4, W);
      oled.drawFastVLine(x + 24, y + 12, 4, W);
      oled.fillRoundRect(x + 4, y + 15, 25, 16, 3, W);
      oled.fillCircle(x + 16, y + 21, 2, K);
      oled.fillRect(x + 15, y + 22, 3, 5, K);
      break;
    case IC_CARD:
      oled.drawRoundRect(x + 1, y + 6, 30, 21, 3, W);
      oled.fillRect(x + 5, y + 11, 7, 6, W);
      oled.drawFastHLine(x + 5, y + 21, 18, W);
      for (int r = 3; r <= 7; r += 2) oled.drawCircleHelper(x + 20, y + 14, r, 0x2 | 0x4, W);
      break;
    case IC_ENROLL:
      oled.fillCircle(x + 12, y + 9, 6, W);
      oled.fillRoundRect(x + 2, y + 18, 20, 13, 5, W);
      oled.fillRect(x + 25, y + 10, 3, 12, W);
      oled.fillRect(x + 20, y + 14, 13, 3, W);
      break;
    default:
      break;
  }
}

void dispScreen(const StatusBar& sb, Icon icon, const String& title,
                const String& line2, const String& line3,
                bool invertTitle, bool bigLine2, int progress) {
  if (!ok || !powered) return;
  oled.clearDisplay();
  drawStatus(sb);
  drawIcon(icon, 2, 22);

  const int tx = 40;
  oled.setTextSize(1);
  if (invertTitle) {
    oled.fillRect(tx - 2, 20, 128 - tx + 2, 11, W);
    oled.setTextColor(K);
  } else {
    oled.setTextColor(W);
  }
  oled.setCursor(tx, 22);
  oled.print(fit(title, 14));
  oled.setTextColor(W);

  if (bigLine2) {
    oled.setTextSize(2);
    oled.setCursor(tx, 36);
    oled.print(fit(line2, 7));
    oled.setTextSize(1);
  } else {
    oled.setCursor(tx, 36);
    oled.print(fit(line2, 14));
  }
  if (line3.length()) {
    oled.setCursor(tx, bigLine2 ? 55 : 48);
    oled.print(fit(line3, 14));
  }
  if (progress >= 0) {
    int p = constrain(progress, 0, 100);
    oled.drawRect(tx, 58, 128 - tx, 6, W);
    oled.fillRect(tx + 1, 59, (126 - tx) * p / 100, 4, W);
  }
  oled.display();
}
