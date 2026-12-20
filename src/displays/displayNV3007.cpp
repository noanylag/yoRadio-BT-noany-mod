#include "../core/options.h"

#if DSP_MODEL==DSP_NV3007_142

// Adapted from SimZs/yoRadio-Fusion's GPL-3.0 NV3007 driver.
#include <initializer_list>
#include "dspcore.h"
#include "../core/config.h"

#ifndef NV3007_SPI_FREQ
  #define NV3007_SPI_FREQ 20000000UL
#endif

#ifndef NV3007_COL_OFFSET
  #define NV3007_COL_OFFSET 12
#endif

#ifndef NV3007_ROW_OFFSET
  #define NV3007_ROW_OFFSET 0
#endif

namespace {

void sendNV3007Command(Adafruit_ST7789* display, uint8_t command,
                       std::initializer_list<uint8_t> data = {}) {
  if (data.size() == 0) {
    display->sendCommand(command);
    return;
  }

  uint8_t buffer[8];
  uint8_t length = 0;
  for (uint8_t value : data) buffer[length++] = value;
  display->sendCommand(command, buffer, length);
}

void initNV3007(Adafruit_ST7789* display) {
  sendNV3007Command(display, 0xFF, {0xA5});
  sendNV3007Command(display, 0x9A, {0x08});
  sendNV3007Command(display, 0x9B, {0x08});
  sendNV3007Command(display, 0x9C, {0xB0});
  sendNV3007Command(display, 0x9D, {0x16});
  sendNV3007Command(display, 0x9E, {0xC4});
  sendNV3007Command(display, 0x8F, {0x55, 0x04});
  sendNV3007Command(display, 0x84, {0x90});
  sendNV3007Command(display, 0x83, {0x7B});
  sendNV3007Command(display, 0x85, {0x33});

  sendNV3007Command(display, 0x60, {0x00});
  sendNV3007Command(display, 0x70, {0x00});
  sendNV3007Command(display, 0x61, {0x02});
  sendNV3007Command(display, 0x71, {0x02});
  sendNV3007Command(display, 0x62, {0x04});
  sendNV3007Command(display, 0x72, {0x04});
  sendNV3007Command(display, 0x6C, {0x29});
  sendNV3007Command(display, 0x7C, {0x29});
  sendNV3007Command(display, 0x6D, {0x31});
  sendNV3007Command(display, 0x7D, {0x31});
  sendNV3007Command(display, 0x6E, {0x0F});
  sendNV3007Command(display, 0x7E, {0x0F});
  sendNV3007Command(display, 0x66, {0x21});
  sendNV3007Command(display, 0x76, {0x21});
  sendNV3007Command(display, 0x68, {0x3A});
  sendNV3007Command(display, 0x78, {0x3A});
  sendNV3007Command(display, 0x63, {0x07});
  sendNV3007Command(display, 0x73, {0x07});
  sendNV3007Command(display, 0x64, {0x05});
  sendNV3007Command(display, 0x74, {0x05});
  sendNV3007Command(display, 0x65, {0x02});
  sendNV3007Command(display, 0x75, {0x02});
  sendNV3007Command(display, 0x67, {0x23});
  sendNV3007Command(display, 0x77, {0x23});
  sendNV3007Command(display, 0x69, {0x08});
  sendNV3007Command(display, 0x79, {0x08});
  sendNV3007Command(display, 0x6A, {0x13});
  sendNV3007Command(display, 0x7A, {0x13});
  sendNV3007Command(display, 0x6B, {0x13});
  sendNV3007Command(display, 0x7B, {0x13});
  sendNV3007Command(display, 0x6F, {0x00});
  sendNV3007Command(display, 0x7F, {0x00});

  sendNV3007Command(display, 0x50, {0x00});
  sendNV3007Command(display, 0x52, {0xD6});
  sendNV3007Command(display, 0x53, {0x08});
  sendNV3007Command(display, 0x54, {0x08});
  sendNV3007Command(display, 0x55, {0x1E});
  sendNV3007Command(display, 0x56, {0x1C});

  sendNV3007Command(display, 0xA0, {0x2B, 0x24, 0x00});
  sendNV3007Command(display, 0xA1, {0x87});
  sendNV3007Command(display, 0xA2, {0x86});
  sendNV3007Command(display, 0xA5, {0x00});
  sendNV3007Command(display, 0xA6, {0x00});
  sendNV3007Command(display, 0xA7, {0x00});
  sendNV3007Command(display, 0xA8, {0x36});
  sendNV3007Command(display, 0xA9, {0x7E});
  sendNV3007Command(display, 0xAA, {0x7E});

  sendNV3007Command(display, 0xB9, {0x85});
  sendNV3007Command(display, 0xBA, {0x84});
  sendNV3007Command(display, 0xBB, {0x83});
  sendNV3007Command(display, 0xBC, {0x82});
  sendNV3007Command(display, 0xBD, {0x81});
  sendNV3007Command(display, 0xBE, {0x80});
  sendNV3007Command(display, 0xBF, {0x01});
  sendNV3007Command(display, 0xC0, {0x02});

  sendNV3007Command(display, 0xC1, {0x00});
  sendNV3007Command(display, 0xC2, {0x00});
  sendNV3007Command(display, 0xC3, {0x00});
  sendNV3007Command(display, 0xC4, {0x33});
  sendNV3007Command(display, 0xC5, {0x7E});
  sendNV3007Command(display, 0xC6, {0x7E});
  sendNV3007Command(display, 0xC8, {0x33, 0x33});
  sendNV3007Command(display, 0xC9, {0x68});
  sendNV3007Command(display, 0xCA, {0x69});
  sendNV3007Command(display, 0xCB, {0x6A});
  sendNV3007Command(display, 0xCC, {0x6B});
  sendNV3007Command(display, 0xCD, {0x33, 0x33});
  sendNV3007Command(display, 0xCE, {0x6C});
  sendNV3007Command(display, 0xCF, {0x6D});
  sendNV3007Command(display, 0xD0, {0x6E});
  sendNV3007Command(display, 0xD1, {0x6F});

  sendNV3007Command(display, 0xAB, {0x03, 0x67});
  sendNV3007Command(display, 0xAC, {0x03, 0x6B});
  sendNV3007Command(display, 0xAD, {0x03, 0x68});
  sendNV3007Command(display, 0xAE, {0x03, 0x6C});
  sendNV3007Command(display, 0xB3, {0x00});
  sendNV3007Command(display, 0xB4, {0x00});
  sendNV3007Command(display, 0xB5, {0x00});
  sendNV3007Command(display, 0xB6, {0x32});
  sendNV3007Command(display, 0xB7, {0x7E});
  sendNV3007Command(display, 0xB8, {0x7E});

  sendNV3007Command(display, 0xE0, {0x00});
  sendNV3007Command(display, 0xE1, {0x03, 0x0F});
  sendNV3007Command(display, 0xE2, {0x04});
  sendNV3007Command(display, 0xE3, {0x01});
  sendNV3007Command(display, 0xE4, {0x0E});
  sendNV3007Command(display, 0xE5, {0x01});
  sendNV3007Command(display, 0xE6, {0x19});
  sendNV3007Command(display, 0xE7, {0x10});
  sendNV3007Command(display, 0xE8, {0x10});
  sendNV3007Command(display, 0xEA, {0x12});
  sendNV3007Command(display, 0xEB, {0xD0});
  sendNV3007Command(display, 0xEC, {0x04});
  sendNV3007Command(display, 0xED, {0x07});
  sendNV3007Command(display, 0xEE, {0x07});
  sendNV3007Command(display, 0xEF, {0x09});
  sendNV3007Command(display, 0xF0, {0xD0});
  sendNV3007Command(display, 0xF1, {0x0E});
  sendNV3007Command(display, 0xF9, {0x17});
  sendNV3007Command(display, 0xF2, {0x2C, 0x1B, 0x0B, 0x20});
  sendNV3007Command(display, 0xE9, {0x29});
  sendNV3007Command(display, 0xEC, {0x04});

  sendNV3007Command(display, 0x35, {0x00});
  sendNV3007Command(display, 0x44, {0x00, 0x10});
  sendNV3007Command(display, 0x46, {0x10});
  sendNV3007Command(display, 0x3A, {0x05});
  sendNV3007Command(display, 0xFF, {0x00});

  sendNV3007Command(display, 0x11);
  delay(120);
  sendNV3007Command(display, 0x29);
  delay(20);
}

}  // namespace

#if DSP_HSPI
DspCore::DspCore(): Adafruit_ST7789(&SPI2, TFT_CS, TFT_DC, TFT_RST) {}
#else
DspCore::DspCore(): Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST) {}
#endif

void DspCore::initDisplay() {
  init(142, 428);
  setSPISpeed(NV3007_SPI_FREQ);
  initNV3007(this);
  setColRowStart(NV3007_COL_OFFSET, NV3007_ROW_OFFSET);
  _colstart2 = NV3007_COL_OFFSET;
  _rowstart2 = NV3007_ROW_OFFSET;
  invert();
  cp437(true);
  flip();
  setTextWrap(false);
  setTextSize(1);
  fillScreen(0x0000);
  wake();
}

void DspCore::clearDsp(bool black) {
  fillScreen(black ? 0 : config.theme.background);
}

void DspCore::flip() {
  setRotation(config.store.flipscreen ? 3 : 1);
}

void DspCore::invert() {
  invertDisplay(config.store.invertdisplay);
}

void DspCore::sleep() {
  enableDisplay(false);
  delay(150);
  enableSleep(true);
  delay(150);
}

void DspCore::wake() {
  enableSleep(false);
  delay(150);
  enableDisplay(true);
  delay(150);
}

#endif
