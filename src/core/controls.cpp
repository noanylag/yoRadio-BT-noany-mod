#include "Arduino.h"
#include "options.h"
#include "controls.h"
#include "config.h"
#include "player.h"
#include "display.h"
#include "network.h"
#include "netserver.h"
#include "commandhandler.h"
#include "../pluginsManager/pluginsManager.h"
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
#include "../bt/bt_bridge.h"
#endif



// === FADER: сброс таймера при активности пользователя (см. main.cpp) ===
#if (BRIGHTNESS_PIN!=255)
  extern void faderReset();
extern volatile bool waitingForPlayerExitFade;
#endif
// === /FADER ===

long encOldPosition  = 0;
long enc2OldPosition  = 0;
int lpId = -1;

#if DSP_MODEL==DSP_DUMMY
#define DUMMYDISPLAY
#endif

#define ISPUSHBUTTONS BTN_LEFT!=255 || BTN_CENTER!=255 || BTN_RIGHT!=255 || ENC_BTNB!=255 || BTN_UP!=255 || BTN_DOWN!=255 || ENC2_BTNB!=255 || BTN_MODE!=255
#if ISPUSHBUTTONS || POWER_BUTTON_PIN!=255
#include "../OneButton/OneButton.h"
#endif
#if ISPUSHBUTTONS
OneButton button[] {{BTN_LEFT, true, BTN_INTERNALPULLUP}, {BTN_CENTER, true, BTN_INTERNALPULLUP}, {BTN_RIGHT, true, BTN_INTERNALPULLUP}, {ENC_BTNB, true, ENC_INTERNALPULLUP}, {BTN_UP, true, BTN_INTERNALPULLUP}, {BTN_DOWN, true, BTN_INTERNALPULLUP}, {ENC2_BTNB, true, ENC2_INTERNALPULLUP}, {BTN_MODE, true, BTN_INTERNALPULLUP}};
constexpr uint8_t nrOfButtons = sizeof(button) / sizeof(button[0]);
#endif
#if POWER_BUTTON_PIN!=255
OneButton powerButton{POWER_BUTTON_PIN, POWER_BUTTON_ACTIVE_LOW, POWER_BUTTON_PULLUP};
#endif
#if POWER_PIN!=255
static_assert(POWER_ACTIVE_LEVEL == HIGH || POWER_ACTIVE_LEVEL == LOW,
              "POWER_ACTIVE_LEVEL must be HIGH or LOW");
static bool powerOutputEnabled = POWER_DEFAULT_ON;

static void togglePowerOutput() {
  powerOutputEnabled = !powerOutputEnabled;
  const uint8_t inactiveLevel = POWER_ACTIVE_LEVEL == HIGH ? LOW : HIGH;
  digitalWrite(POWER_PIN, powerOutputEnabled ? POWER_ACTIVE_LEVEL : inactiveLevel);
}
#endif

static void cycleSdPlaylistView() {
#if SDC_CS!=255
  if (config.getMode() != PM_SDCARD) return;

  if (display.mode() != STATIONS) {
    config.sdPlaylistSelectMode = false;
    display.currentPlItem = config.lastStation();
    display.resetQueue();
    display.putRequest(NEWMODE, STATIONS);
    display.putRequest(DRAWPLAYLIST, display.currentPlItem);
    return;
  }

  if (!config.sdPlaylistSelectMode) {
    if (config.sdPlaylistCount() == 0) return;
    config.sdPlaylistSelectMode = true;
    display.currentPlItem = config.store.lastSdPlaylist + 1;
    display.resetQueue();
    display.putRequest(DRAWPLAYLIST, display.currentPlItem);
    return;
  }

  config.sdPlaylistSelectMode = false;
  display.currentPlItem = config.lastStation();
  display.resetQueue();
  display.putRequest(NEWMODE, PLAYER);
#endif
}

static void toggleSdPlaylistSelectMode() {
#if SDC_CS!=255
  if (config.getMode() != PM_SDCARD) return;
  const bool inStations = display.mode() == STATIONS;
  config.sdPlaylistSelectMode = inStations ? !config.sdPlaylistSelectMode : true;
  display.currentPlItem = config.sdPlaylistSelectMode
      ? config.store.lastSdPlaylist + 1 : config.lastStation();
  display.resetQueue();
  if (!inStations) display.putRequest(NEWMODE, STATIONS);
  display.putRequest(DRAWPLAYLIST, display.currentPlItem);
#endif
}

static void navigateSdPlaylist(bool next) {
#if SDC_CS!=255
  if (config.getMode() != PM_SDCARD) return;
  const uint16_t count = config.sdPlaylistCount();
  if (count == 0) return;

  if (!config.sdPlaylistSelectMode || display.mode() != STATIONS) {
    config.sdPlaylistSelectMode = true;
    display.currentPlItem = config.store.lastSdPlaylist + 1;
    display.resetQueue();
    display.putRequest(NEWMODE, STATIONS);
  }

  int playlist = display.currentPlItem + (next ? 1 : -1);
  if (playlist < 1) playlist = count;
  if (playlist > count) playlist = 1;
  display.currentPlItem = playlist;
  display.putRequest(DRAWPLAYLIST, playlist);
#else
  (void)next;
#endif
}

#if ENC_HALFQUARD==false
#define ENCODER_STEPS 4
#elif ENC_HALFQUARD==true
#define ENCODER_STEPS 2
#elif ENC_HALFQUARD==255
#define ENCODER_STEPS 1
#endif
#if ENC2_HALFQUARD==false
#define ENCODER2_STEPS 4
#elif ENC2_HALFQUARD==true
#define ENCODER2_STEPS 2
#elif ENC2_HALFQUARD==255
#define ENCODER2_STEPS 1
#endif

#if (ENC_BTNL!=255 && ENC_BTNR!=255) || (ENC2_BTNL!=255 && ENC2_BTNR!=255)
  #include "../yoEncoder/yoEncoder.h"
  #if (ENC_BTNL!=255 && ENC_BTNR!=255)
    yoEncoder encoder = yoEncoder(ENC_BTNL, ENC_BTNR, ENCODER_STEPS, ENC_INTERNALPULLUP);
  #endif
  #if (ENC2_BTNL!=255 && ENC2_BTNR!=255)
    yoEncoder encoder2 = yoEncoder(ENC2_BTNL, ENC2_BTNR, ENCODER2_STEPS, ENC2_INTERNALPULLUP);
  #endif
#endif

#if (TS_MODEL!=TS_MODEL_UNDEFINED) && (DSP_MODEL!=DSP_DUMMY)
  #include "touchscreen.h"
  TouchScreen touchscreen;
#endif

#if IR_PIN!=255
#include <assert.h>

#include "../IRremoteESP8266/IRrecv.h"
#include "../IRremoteESP8266/IRremoteESP8266.h"
#include "../IRremoteESP8266/IRac.h"
#include "../IRremoteESP8266/IRtext.h"
#include "../IRremoteESP8266/IRutils.h"
uint8_t irVolRepeat = 0;
//const uint16_t kCaptureBufferSize = 1024;
const uint16_t kMinUnknownSize = 12;
#define LEGACY_TIMING_INFO false

void irUpDown(bool down) {
  const bool upDownSkipStations = config.store.skipPlaylistUpDown || ENC2_BTNL != 255;
  if (display.mode() == STATIONS) {
    if (upDownSkipStations) {
      controlsEvent(down);
    } else {
      player.stepVol(!down);
    }
    return;
  }
  if (display.mode() == PLAYER && upDownSkipStations) {
    if (down) player.next(); else player.prev();
    return;
  }
  controlsEvent(!down);
}

IRrecv irrecv(IR_PIN, IR_BUFSIZE, IR_TIMEOUT, true);
decode_results irResults;
#endif

#if ENC_BTNL!=255
void IRAM_ATTR readEncoderISR()
{
  if((SDC_CS==255 && display.mode()==LOST) || display.mode()==UPDATING) return;
  encoder.readEncoder_ISR();
}
#endif
#if ENC2_BTNL!=255
void IRAM_ATTR readEncoder2ISR()
{
  if((SDC_CS==255 && display.mode()==LOST) || display.mode()==UPDATING) return;
  encoder2.readEncoder_ISR();
}
#endif

static volatile bool controlsTaskIsRunning = false;

static void controlsTask(void *parameter) {
  (void)parameter;
  for (;;) {
    loopControls();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

void initControls() {
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED && BLUETOOTH_PIN != 255
  pinMode(BLUETOOTH_PIN, OUTPUT);
  digitalWrite(BLUETOOTH_PIN, !BLUETOOTH_ACTIVE_LEVEL);
#if defined(BLUETOOTH_ACTIVITY_PIN) && BLUETOOTH_ACTIVITY_PIN != 255
  pinMode(BLUETOOTH_ACTIVITY_PIN,
          BLUETOOTH_ACTIVITY_ACTIVE_LEVEL == HIGH ? INPUT_PULLDOWN : INPUT_PULLUP);
#endif
#endif

  
#if ENC_BTNL!=255
  encoder.begin();
  encoder.setup(readEncoderISR);
  encoder.setBoundaries(0, 254, true);
  encoder.setAcceleration(config.store.encacc);
#endif
#if ENC2_BTNL!=255
  encoder2.begin();
  encoder2.setup(readEncoder2ISR);
  encoder2.setBoundaries(0, 254, true);
  encoder2.setAcceleration(config.store.encacc);
#endif

#if ISPUSHBUTTONS
  for (int i = 0; i < nrOfButtons; i++)
  {
    if ((i == 0 && BTN_LEFT == 255) || (i == 1 && BTN_CENTER == 255) || (i == 2 && BTN_RIGHT == 255) || (i == 3 && ENC_BTNB == 255) || (i == 4 && BTN_UP == 255) || (i == 5 && BTN_DOWN == 255) || (i == 6 && ENC2_BTNB == 255) || (i == 7 && BTN_MODE == 255)) continue;
    button[i].attachClick([](void* p) {
      onBtnClick((int)p);
    }, (void*)i);
           button[i].attachDoubleClick([](void* p) {
      onBtnDoubleClick((int)p);
    }, (void*)i);
    button[i].attachMultiClick([](void* p) {
      onBtnMultiClick((int)p);
    }, (void*)i);
    button[i].attachLongPressStart([](void* p) {
      onBtnLongPressStart((int)p);
    }, (void*)i);

    button[i].attachLongPressStop([](void* p) {
      onBtnLongPressStop((int)p);
    }, (void*)i);
    button[i].setClickTicks(BTN_CLICK_TICKS);
    button[i].setPressTicks(BTN_PRESS_TICKS);
  }
#endif
#if POWER_PIN!=255
  const uint8_t inactiveLevel = POWER_ACTIVE_LEVEL == HIGH ? LOW : HIGH;
  digitalWrite(POWER_PIN, powerOutputEnabled ? POWER_ACTIVE_LEVEL : inactiveLevel);
  pinMode(POWER_PIN, OUTPUT);
#endif
#if POWER_BUTTON_PIN!=255
  powerButton.setClickTicks(BTN_CLICK_TICKS);
  powerButton.attachClick([]() {
    togglePowerOutput();
  });
#endif
#if (TS_MODEL!=TS_MODEL_UNDEFINED) && (DSP_MODEL!=DSP_DUMMY)
  touchscreen.init(display.width(), display.height());
#endif
#if IR_PIN!=255
  pinMode(IR_PIN, INPUT);
  assert(irutils::lowLevelSanityCheck() == 0);
#if DECODE_HASH
  irrecv.setUnknownThreshold(kMinUnknownSize);
#endif  // DECODE_HASH
  irrecv.setTolerance(config.store.irtlp);
  irrecv.enableIRIn();
#endif // IR_PIN!=255
  BaseType_t taskResult = xTaskCreate(controlsTask, "controls", 4096, nullptr, 1, nullptr);
  controlsTaskIsRunning = taskResult == pdPASS;
  if (!controlsTaskIsRunning) {
    Serial.printf("##[ERROR]#\tFailed to create controls task (%d)\n", (int)taskResult);
  }
}

bool controlsTaskStarted() {
  return controlsTaskIsRunning;
}

void loopControls() {
  if(display.mode()==UPDATING || display.mode()==SDCHANGE) return;
  if(SDC_CS==255 && display.mode()==LOST) return;
  if(ctrls_on_loop) ctrls_on_loop();
#if ENC_BTNL!=255
  encoder1Loop();
#endif
#if ENC2_BTNL!=255
  encoder2Loop();
#endif
#if ISPUSHBUTTONS
  for (unsigned i = 0; i < nrOfButtons; i++)
  {
    if ((i == 0 && BTN_LEFT == 255) || (i == 1 && BTN_CENTER == 255) || (i == 2 && BTN_RIGHT == 255) || (i == 3 && ENC_BTNB == 255) || (i == 4 && BTN_UP == 255) || (i == 5 && BTN_DOWN == 255) || (i == 6 && ENC2_BTNB == 255)) continue;
    button[i].tick();
    if (lpId >= 0) {
      if (DSP_MODEL == DSP_DUMMY && (lpId == 4 || lpId == 5)) continue;
      onBtnDuringLongPress(lpId);
    }
  }
#endif
#if POWER_BUTTON_PIN!=255
  powerButton.tick();
#endif
#if IR_PIN!=255
  irLoop();
#endif
#if (TS_MODEL!=TS_MODEL_UNDEFINED) && (DSP_MODEL!=DSP_DUMMY)
  if (network.status == CONNECTED || network.status==SDREADY) touchscreen.loop();
#endif
}
#if ENC_BTNL!=255 || ENC2_BTNL!=255
void encodersLoop(yoEncoder *enc, bool first){
  if (network.status != CONNECTED && network.status!=SDREADY) return;
  if(display.mode()==LOST) return;
  int8_t encoderDelta = enc->encoderChanged();
  if (encoderDelta!=0)
  {
    // === FADER: сброс таймера при вращении энкодера ===
    #if (BRIGHTNESS_PIN!=255)
      faderReset();
    #endif
    // === /FADER ===
    uint8_t encBtnState = digitalRead(first?ENC_BTNB:ENC2_BTNB);
#   if defined(DUMMYDISPLAY) && !defined(USE_NEXTION)
    first = first?(first && encBtnState):(!encBtnState);
    if(first){
      int nv = config.store.volume+encoderDelta;
      if(nv<0) nv=0;
      if(nv>254) nv=254;
      player.setVol((uint8_t)nv);  
    }else{
      if(encoderDelta > 0) player.next(); else player.prev();
    }
#   else
    if(first){
      controlsEvent(encoderDelta > 0, encoderDelta);
    }else{
      if (encBtnState == HIGH && display.mode() == PLAYER) {
        if(config.store.skipPlaylistUpDown){
          if(encoderDelta > 0) player.next(); else player.prev();
          return;
        }
        display.putRequest(NEWMODE, STATIONS);
        while(display.mode() != STATIONS) {delay(10);}
      }
      controlsEvent(encoderDelta > 0, encoderDelta);
    }
#   endif
  }
}
#endif

#if ENC_BTNL!=255
void encoder1Loop() {
  encodersLoop(&encoder, true);
}
#endif

#if ENC2_BTNL!=255
void encoder2Loop() {
  encodersLoop(&encoder2, false);
}
#endif

#if IR_PIN!=255
void irBlink() {
  if(REAL_LEDBUILTIN==255) return;
  if (player.status() == STOPPED) {
    for (uint8_t i = 0; i < 7; i++) {
      digitalWrite(REAL_LEDBUILTIN, !digitalRead(REAL_LEDBUILTIN));
      delay(100);
    }
  }
}

void irNumber(uint8_t num) {
  uint16_t s;
  if (display.numOfNextStation == 0 && num == 0) return;
  display.putRequest(NEWMODE, NUMBERS);
  if (display.numOfNextStation > UINT16_MAX / 10) return;
  s = display.numOfNextStation * 10 + num;
  if (s > config.playlistLength()) return;
  display.numOfNextStation = s;
  display.putRequest(NEXTSTATION, s);
}

void irLoop() {
  if (irrecv.decode(&irResults)) {
    
                
    // === FADER: сброс таймера при любом ИК-событии ===

    #if (BRIGHTNESS_PIN!=255)
      if (!config.bluetoothActive) faderReset();
    #endif
    // === /FADER ===
    if(irResults.value<256) {
      irrecv.resume();
      return;
    }
        if (netserver.irRecordEnable) {

      Serial.print(resultToHumanReadableBasic(&irResults));
      Serial.println("--------------------------");
      config.setIrCode(config.irindex, config.irchck, irResults.value);
      netserver.irToWs(typeToString(irResults.decode_type, irResults.repeat).c_str(), irResults.value);
      irrecv.resume();
      return;
    }
    if (!irResults.repeat) {
      irVolRepeat = 0;
    }
    switch (irVolRepeat) {
      case 1: {
          if (config.bluetoothActive) controlsEvent(true);
          else irUpDown(false);
          break;
        }
      case 2: {
          if (config.bluetoothActive) controlsEvent(false);
          else irUpDown(true);
          break;
        }
    }
    static uint64_t lastIrKey = 0;
    if (irResults.repeat && irResults.value == kRepeat) {

      if (display.mode() == STATIONS && !config.bluetoothActive &&
            lastIrKey != 0 &&
            (network.status == CONNECTED || network.status == SDREADY)) {
        for (int target = 0; target < IR_BUTTON_COUNT; target++) {
            bool handled = false;
            for (int j = 0; j < 3; j++) {
              if (config.irCode(target, j) != lastIrKey) continue;
              const uint8_t action = config.irAction(target);
              if (action == IR_PREV || action == IR_NEXT) {
                controlsEvent(action == IR_NEXT);
              }
              handled = true;
              break;
            }
            if (handled) break;
        }
      }
      irrecv.resume();
      return;
    }
    if (!irResults.repeat) {
      lastIrKey = irResults.value;
    }
    for(int target=0; target<IR_BUTTON_COUNT; target++){
      for(int j=0; j<3; j++){
        if(config.irCode(target, j)==irResults.value){
          uint8_t action = config.irAction(target);
          if (action == IR_NONE) {
            target = IR_BUTTON_COUNT;
            break;
          }
          if (config.getMode() == PM_SDCARD && irResults.repeat &&
              (action == IR_HASH || action == IR_SD_PLAYLISTS || action == IR_PAUSE)) {
            irrecv.resume();
            return;
          }
#if POWER_PIN!=255
          if (action == IR_POWER) {
            static uint64_t lastPowerCode = 0;
            static uint32_t lastPowerTick = 0;
            const uint32_t now = millis();
            const bool repeated = irResults.repeat ||
                (irResults.value == lastPowerCode &&
                 static_cast<uint32_t>(now - lastPowerTick) < 400);
            lastPowerCode = irResults.value;
            lastPowerTick = now;
            if (!repeated) togglePowerOutput();
            irrecv.resume();
            return;
          }
#endif
                              #if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
          if (config.bluetoothActive) {
            switch (action) {
              case IR_BLUETOOTH:
              case IR_AST:
                if (!irResults.repeat) config.toggleBluetooth();
                break;
              case IR_BT_SOURCE:
                if (!irResults.repeat) {
                  cmd.exec("btsource", btBridge.isSource() ? "0" : "1", 0);
                }
                break;
              case IR_UP:
                controlsEvent(true);
                irVolRepeat = 1;
                break;
              case IR_DOWN:
                controlsEvent(false);
                irVolRepeat = 2;
                break;
              case IR_PLAY:
              case IR_PAUSE:
                if (!irResults.repeat) {
                  bool playing = (btBridge.state().status.play == JBT_PLAY_PLAYING);
                  btBridge.sendKey(playing ? JBT_KEY_PAUSE : JBT_KEY_PLAY);
                }
                break;
              case IR_NEXT:
              case IR_SD_NEXT:
              case IR_SEEK_FORWARD:
                if (!irResults.repeat) btBridge.sendKey(JBT_KEY_NEXT);
                break;
              case IR_PREV:
              case IR_SD_PREV:
              case IR_SEEK_BACK:
                if (!irResults.repeat) btBridge.sendKey(JBT_KEY_PREV);
                break;
              default:
                break;
            }
            irrecv.resume();
            return;
          }
#endif





          if (network.status != CONNECTED && network.status!=SDREADY && action!=IR_AST && action!=IR_BLUETOOTH) {
            irrecv.resume();
            return;
          }
          if(action!=IR_AST && action!=IR_BLUETOOTH && display.mode()==LOST) {
            irrecv.resume();
            return;
          }

       #if (BRIGHTNESS_PIN!=255)
         const bool exitInProgress = waitingForPlayerExitFade;
       #else
         const bool exitInProgress = false;
       #endif
              if (action == IR_PLAY && !exitInProgress &&
           (config.isScreensaver || display.mode() == SCREENSAVER || display.mode() == SCREENBLANK)) {
         if (display.mode() == SCREENSAVER || display.mode() == SCREENBLANK) {
           config.screensaverTicks = SCREENSAVERSTARTUPDELAY;
           config.screensaverPlayingTicks = SCREENSAVERSTARTUPDELAY;
           display.putRequest(NEWMODE, config.bluetoothActive ? BLUETOOTH : PLAYER);
         }
         if (!config.bluetoothActive && player.isPaused()) player.toggle();
         irResults.value = 0;
         irrecv.resume();
         return;
       }


          switch (action){
            case IR_PLAY: {
                if (display.mode() != VOL) irBlink();
                if(config.bluetoothActive) break;
                if (player.isPaused()) {
                  display.numOfNextStation = 0;
                  if (display.mode() != PLAYER) display.putRequest(NEWMODE, PLAYER);
                  player.toggle();
                  break;
                }
                if (display.mode() == NUMBERS) {
                  const uint16_t station = display.numOfNextStation;
                  display.putRequest(NEWMODE, PLAYER);
                  display.numOfNextStation = 0;
#if defined(DUMMYDISPLAY)
                  player.sendCommand({PR_PLAY, station});
#else
                  display.putRequest(CLOSEPLAYLIST, station);
#endif
                  break;
                }
                onBtnClick(1);
                break;
              }
            case IR_PREV: {
                if (!config.bluetoothActive) {
                  if (display.mode() == STATIONS) controlsEvent(false);
                  else player.prev(display.mode() != SCREENSAVER && display.mode() != SCREENBLANK);
                }
                break;
              }
            case IR_NEXT: {
                if (!config.bluetoothActive) {
                  if (display.mode() == STATIONS) controlsEvent(true);
                  else player.next(display.mode() != SCREENSAVER && display.mode() != SCREENBLANK);
                }
                break;
              }
            case IR_UP: {
                irUpDown(false);
                irVolRepeat = 1;
                break;
              }
            case IR_DOWN: {
                irUpDown(true);
                irVolRepeat = 2;
                break;
              }
            case IR_HASH: {
                if (display.mode() == NUMBERS) {
                  display.putRequest(NEWMODE, PLAYER);
                  display.numOfNextStation = 0;
                  break;
                }
              if (config.getMode() == PM_SDCARD) {
                cycleSdPlaylistView();
                break;
              }
                const displayMode_e currentMode = display.mode();
                display.putRequest(NEWMODE,
                    currentMode == PLAYER || currentMode == SCREENSAVER || currentMode == SCREENBLANK
                        ? STATIONS : PLAYER);
                break;
              }
              case IR_POWER: {
                break;
              }
              case IR_SD_PLAYLISTS: {
                cycleSdPlaylistView();
                break;
              }
              case IR_SEEK_BACK: {
                player.seekSDBy(-SD_SEEK_STEP_SECONDS);
                break;
              }
              case IR_SEEK_FORWARD: {
                player.seekSDBy(SD_SEEK_STEP_SECONDS);
                break;
              }
              case IR_SD_PREV: {
                navigateSdPlaylist(false);
                break;
              }
              case IR_SD_NEXT: {
                navigateSdPlaylist(true);
                break;
              }
              case IR_PAUSE: {
                player.pauseSD();
                break;
              }
                       case IR_BLUETOOTH: {
                config.toggleBluetooth();
                break;
              }
                        case IR_BT_SOURCE: {
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
                if (!irResults.repeat) {
                  cmd.exec("btsource", btBridge.isSource() ? "0" : "1", 0);
                }
#endif
                break;
              }



            case IR_0: { irNumber(0); break; }
            case IR_1: { irNumber(1); break; }
            case IR_2: { irNumber(2); break; }
            case IR_3: { irNumber(3); break; }
            case IR_4: { irNumber(4); break; }
            case IR_5: { irNumber(5); break; }
            case IR_6: { irNumber(6); break; }
            case IR_7: { irNumber(7); break; }
            case IR_8: { irNumber(8); break; }
            case IR_9: { irNumber(9); break; }
            case IR_AST: {
                onBtnClick(EVT_BTNMODE);
                break;
              }
          }
          target=IR_BUTTON_COUNT;
          break;
        }
      }
    }
    irrecv.resume();
  }
}

#endif // if IR_PIN!=255

void onBtnLongPressStart(int id) {
  // === FADER: сброс таймера при начале долгого нажатия ===
  #if (BRIGHTNESS_PIN!=255)
    faderReset();
  #endif
  // === /FADER ===
  switch ((controlEvt_e)id) {
    case EVT_BTNLEFT:
    case EVT_BTNRIGHT:
    case EVT_BTNUP:
    case EVT_BTNDOWN: {
        lpId = id;
        break;
      }
    case EVT_BTNCENTER:
    case EVT_ENCBTNB: {
#       if defined(DUMMYDISPLAY) && !defined(USE_NEXTION)
        break;
#       endif
        if (id == EVT_ENCBTNB && config.getMode() == PM_SDCARD &&
            display.mode() == STATIONS) {
          toggleSdPlaylistSelectMode();
          break;
        }
        display.putRequest(NEWMODE, display.mode() == PLAYER ? STATIONS : PLAYER);
        break;
      }
    case EVT_ENC2BTNB: {
#       if defined(DUMMYDISPLAY) && !defined(USE_NEXTION)
        break;
#       endif
        display.putRequest(NEWMODE, display.mode() == PLAYER ? VOL : PLAYER);
        break;
      }
    case EVT_BTNMODE: {
        //config.doSleepW();
        display.putRequest(NEWMODE, SLEEPING);
        break;
      }
    default: break;
  }
}

void onBtnLongPressStop(int id) {
  switch ((controlEvt_e)id) {
    case EVT_BTNLEFT:
    case EVT_BTNRIGHT:
    case EVT_BTNUP:
    case EVT_BTNDOWN: {
        lpId = -1;
        break;
      }
    case EVT_BTNMODE: {
        config.doSleepW();
        break;
      }
    default:
        break;
  }
}

unsigned long lpdelay;
boolean checklpdelay(int m, unsigned long &tstamp) {
  if (millis() - tstamp > m) {
    tstamp = millis();
    return true;
  } else {
    return false;
  }
}

void onBtnDuringLongPress(int id) {
  if (network.status != CONNECTED && network.status!=SDREADY) return;
  if (checklpdelay(BTN_LONGPRESS_LOOP_DELAY, lpdelay)) {
    // === FADER: сброс таймера при долгом нажатии ===
    #if (BRIGHTNESS_PIN!=255)
      faderReset();
    #endif
    // === /FADER ===
    switch ((controlEvt_e)id) {
      case EVT_BTNLEFT: {
          controlsEvent(false);
          break;
        }
      case EVT_BTNRIGHT: {
          controlsEvent(true);
          break;
        }
            case EVT_BTNUP:
      case EVT_BTNDOWN: {
          if (display.mode() == PLAYER) {
            display.putRequest(NEWMODE, STATIONS);
          }


          if (display.mode() == STATIONS) {
            controlsEvent(id == EVT_BTNDOWN);
          }
          break;
        }
      default:
          break;
    }
  }
}

void controlsEvent(bool toRight, int8_t volDelta) {
  if (display.mode() == NUMBERS) {
    display.numOfNextStation = 0;
    display.putRequest(NEWMODE, PLAYER);
  }
  if (display.mode() != STATIONS) {
    #if !defined(DUMMYDISPLAY) || defined(USE_NEXTION)
      display.putRequest(NEWMODE, VOL);
    #endif
    if(volDelta!=0){
      int nv = config.store.volume+volDelta;
      if(nv<0) nv=0;
      if(nv>254) nv=254;
      player.setVol((uint8_t)nv);
    }else{
      player.stepVol(toRight);
    }
  }
  if (display.mode() == STATIONS) {
    display.resetQueue();
    int p = toRight ? display.currentPlItem + 1 : display.currentPlItem - 1;
    uint16_t cs = config.playlistLength();
    if (p < 1) p = cs;
    if (p > cs) p = 1;
    display.currentPlItem = p;
    display.putRequest(DRAWPLAYLIST, p);
  }
}

void onBtnClick(int id) {
  bool passBnCenter = (controlEvt_e)id==EVT_BTNCENTER || (controlEvt_e)id==EVT_ENCBTNB || (controlEvt_e)id==EVT_ENC2BTNB;
  controlEvt_e btnid = static_cast<controlEvt_e>(id);
  pm.on_btn_click(btnid);
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  if (btnid == EVT_ENCBTNB && display.mode() == LOST) {
    config.toggleBluetooth();
    return;
  }
#endif
  if (network.status != CONNECTED && network.status!=SDREADY && (controlEvt_e)id!=EVT_BTNMODE && !passBnCenter) return;
  #if (BRIGHTNESS_PIN!=255)
    const bool exitInProgress = waitingForPlayerExitFade;
  #else
    const bool exitInProgress = false;
  #endif
    if (passBnCenter && !exitInProgress &&
      (display.mode() == SCREENSAVER || display.mode() == SCREENBLANK)) {
    config.screensaverTicks = SCREENSAVERSTARTUPDELAY;
    config.screensaverPlayingTicks = SCREENSAVERSTARTUPDELAY;
    display.putRequest(NEWMODE, config.bluetoothActive ? BLUETOOTH : PLAYER);
    #ifdef DSP_LCD
      delay(200);
    #endif
    return;
  }

  // === FADER: сброс таймера при обычном клике ===
  #if (BRIGHTNESS_PIN!=255)
    faderReset();
  #endif
  // === /FADER ===
  switch (btnid) {
    case EVT_BTNLEFT: {
        controlsEvent(false);
        break;
      }
    case EVT_BTNCENTER:
    case EVT_ENCBTNB:
    case EVT_ENC2BTNB: {
                if (display.mode() == VOL) {
          display.putRequest(NEWMODE, config.bluetoothActive ? BLUETOOTH : PLAYER);
          break;
        }
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
        if (display.mode() == BLUETOOTH) {
          bool playing = (btBridge.state().status.play == JBT_PLAY_PLAYING);
          btBridge.sendKey(playing ? JBT_KEY_PAUSE : JBT_KEY_PLAY);
          break;
        }
#endif


               if (display.mode() == NUMBERS) {
          display.numOfNextStation = 0;
          display.putRequest(NEWMODE, PLAYER);
        }
        if (display.mode() == PLAYER || exitInProgress) {
          player.toggle();
        }
        if (display.mode() == STATIONS) {

          if (config.getMode() == PM_SDCARD && config.sdPlaylistSelectMode) {
            const uint8_t selectedPlaylist = display.currentPlItem > 0 ?
                display.currentPlItem - 1 : 0;
            if (config.setSdPlaylist(selectedPlaylist)) {
              display.currentPlItem = 1;
              if (player.isRunning()) player.sendCommand({PR_PLAY, 1});
              display.resetQueue();
              display.putRequest(DRAWPLAYLIST, 1);
              netserver.requestOnChange(GETINDEX, 0);
            } else {
              Serial.printf("##[ERROR]#\tInvalid SD playlist %u\n", selectedPlaylist);
            }
            break;
          }
          display.putRequest(NEWMODE, PLAYER);
          #ifdef DSP_LCD
            delay(200);
          #endif
          display.putRequest(CLOSEPLAYLIST, display.currentPlItem);
          //player.sendCommand({PR_PLAY, display.currentPlItem});
        }
        if(network.status==SOFT_AP || display.mode()==LOST){
          #ifdef USE_SD
            config.changeMode();
          #endif
        }
        break;
      }
    case EVT_BTNRIGHT: {
        controlsEvent(true);
        break;
      }
    case EVT_BTNUP:
    case EVT_BTNDOWN: {
        if (DSP_MODEL == DSP_DUMMY) {
          if (id == EVT_BTNUP) {
            player.next();
          } else {
            player.prev();
          }
        } else {
          if (display.mode() == PLAYER) {
            if(config.store.skipPlaylistUpDown || ENC2_BTNL!=255){
              if (id == EVT_BTNUP) {
                player.prev();
              } else {
                player.next();
              }
            }else{

              display.putRequest(NEWMODE, STATIONS);
            }
          }
          if (display.mode() == STATIONS) {
            controlsEvent(id == EVT_BTNDOWN);
          }
        }
        break;
      }
    #ifdef USE_SD
    case EVT_BTNMODE: {
      config.changeMode();
      break;
    }
    #endif
    default: break;
  }
}

void onBtnDoubleClick(int id) {
  // === FADER: сброс таймера при двойном клике ===
  #if (BRIGHTNESS_PIN!=255)
    faderReset();
  #endif
  // === /FADER ===
    if (display.mode() == SCREENSAVER || display.mode() == SCREENBLANK) {
    display.putRequest(NEWMODE, config.bluetoothActive ? BLUETOOTH : PLAYER);
    return;
  }

  if ((controlEvt_e)id != EVT_ENCBTNB) return;
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  if (display.mode() == PLAYER || display.mode() == BLUETOOTH || display.mode() == LOST) {
    config.cycleSource();
  }
#else
  switch ((controlEvt_e)id) {
    case EVT_BTNLEFT: {
        if (display.mode() != PLAYER) return;
        if (network.status != CONNECTED && network.status!=SDREADY) return;
        player.prev();
        break;
      }
    case EVT_BTNCENTER:
    case EVT_ENCBTNB:
    case EVT_ENC2BTNB: {
        //display.putRequest(NEWMODE, display.mode() == PLAYER ? VOL : PLAYER);
        onBtnClick(EVT_BTNMODE);
        break;
      }
    case EVT_BTNRIGHT: {
        if (display.mode() != PLAYER) return;
        if (network.status != CONNECTED && network.status!=SDREADY) return;
        player.next();
        break;
      }
    default:
        break;
  }
#endif
}

void onBtnMultiClick(int id) {
#if (BRIGHTNESS_PIN!=255)
  faderReset();
#endif
#if ISPUSHBUTTONS
  if ((controlEvt_e)id != EVT_ENCBTNB) return;
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  if (button[3].getNumberClicks() == 3) {
    cmd.exec("btsource", btBridge.isSource() ? "0" : "1", 0);
  }
#endif
#else
  (void)id;
#endif
}


void setIRTolerance(uint8_t tl){

  config.saveValue(&config.store.irtlp, tl);
#if IR_PIN!=255
  irrecv.setTolerance(config.store.irtlp);
#endif
}
void setEncAcceleration(uint16_t acc){
  config.saveValue(&config.store.encacc, acc);
#if ENC_BTNL!=255
  encoder.setAcceleration(config.store.encacc);
#endif
#if ENC2_BTNL!=255
  encoder2.setAcceleration(config.store.encacc);
#endif
}
void flipTS(){
#if (TS_MODEL!=TS_MODEL_UNDEFINED) && (DSP_MODEL!=DSP_DUMMY)
  touchscreen.flip();
#endif
}