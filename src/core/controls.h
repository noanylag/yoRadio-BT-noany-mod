#ifndef controls_h
#define controls_h
#include "common.h"

#if IR_PIN!=255
enum : uint8_t {
  IR_UP=0, IR_PREV=1, IR_PLAY=2, IR_NEXT=3, IR_DOWN=4,
  IR_1=5, IR_2=6, IR_3=7, IR_4=8, IR_5=9, IR_6=10, IR_7=11, IR_8=12, IR_9=13,
  IR_AST=14, IR_0=15, IR_HASH=16, IR_BLUETOOTH=17,
  IR_POWER=18, IR_SD_PLAYLISTS=19, IR_SEEK_BACK=20, IR_SEEK_FORWARD=21,
  IR_SD_PREV=22, IR_SD_NEXT=23, IR_PAUSE=24, IR_BT_SOURCE=25, IR_NONE=255
};
#endif



boolean checklpdelay(int m, unsigned long &tstamp);

void initControls();
void loopControls();
bool controlsTaskStarted();
#if (ENC_BTNL!=255 && ENC_BTNR!=255) || (ENC2_BTNL!=255 && ENC2_BTNR!=255)
class yoEncoder;
void encodersLoop(yoEncoder *enc, bool first=true);
#endif
void encoder1Loop();
void encoder2Loop();
void irLoop();
void irNumber(uint8_t num);
void irBlink();
void controlsEvent(bool toRight, int8_t volDelta = 0);

void onBtnClick(int id);
void onBtnDoubleClick(int id);
void onBtnMultiClick(int id);
void onBtnDuringLongPress(int id);

void onBtnLongPressStart(int id);
void onBtnLongPressStop(int id);

void setIRTolerance(uint8_t tl);
void setEncAcceleration(uint16_t acc);
void flipTS();

extern __attribute__((weak)) void ctrls_on_loop();

#endif
