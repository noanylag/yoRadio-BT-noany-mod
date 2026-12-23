#include "options.h"
#include "config.h"
#include "display.h"
#include "player.h"
#include "network.h"
#include "netserver.h"
#include "controls.h"
#include "timekeeper.h"
#include "telnet.h"
#include "rtcsupport.h"
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
#include "../bt/bt_bridge.h"
#endif

#include "../displays/tools/l10n.h"
#if defined(USE_SD) || defined(USE_USB_HOST)
#include "sdmanager.h"
#endif
#ifdef USE_NEXTION
#include "../displays/nextion.h"
#endif
#include <cstddef>

#if DSP_MODEL==DSP_DUMMY
#define DUMMYDISPLAY
#endif

Config config;

void u8fix(char *src){
  char last = src[strlen(src)-1]; 
  if ((uint8_t)last >= 0xC2) src[strlen(src)-1]='\0';
}

bool Config::_isFSempty() {
  const char* reqiredFiles[] = {"dragpl.js.gz","ir.css.gz","irrecord.html.gz","ir.js.gz","logo.svg.gz","options.html.gz","player.html.gz","script.js.gz",
        "search.html.gz", "style.css.gz","updform.html.gz","theme.css"};
  const uint8_t reqiredFilesSize = 12;
  char fullpath[28];
  if(SPIFFS.exists("/www/settings.html")) SPIFFS.remove("/www/settings.html");
  if(SPIFFS.exists("/www/update.html")) SPIFFS.remove("/www/update.html");
  if(SPIFFS.exists("/www/index.html")) SPIFFS.remove("/www/index.html");
  if(SPIFFS.exists("/www/ir.html")) SPIFFS.remove("/www/ir.html");
  if(SPIFFS.exists("/www/elogo.png")) SPIFFS.remove("/www/elogo.png");
  if(SPIFFS.exists("/www/elogo84.png")) SPIFFS.remove("/www/elogo84.png");
  for (uint8_t i=0; i<reqiredFilesSize; i++){
    sprintf(fullpath, "/www/%s", reqiredFiles[i]);
    if(!SPIFFS.exists(fullpath)) {
      Serial.println(fullpath);
      return true;
    }
  }
  return false;
}

void Config::init() {
  EEPROM.begin(EEPROM_SIZE);
  sdResumePos = 0;
  screensaverTicks = 0;
  screensaverPlayingTicks = 0;
  newConfigMode = 0;
  isScreensaver = false;
  sdPlaylistSelectMode = false;
  memset(tmpBuf, 0, BUFLEN);
#if RTCSUPPORTED
  _rtcFound = false;
  BOOTLOG("RTC begin(SDA=%d,SCL=%d)", RTC_SDA, RTC_SCL);
  if(rtc.init()){
    BOOTLOG("done");
    _rtcFound = true;
  }else{
    BOOTLOG("[ERROR] - Couldn't find RTC");
  }
#endif
  emptyFS = true;
#if IR_PIN!=255
    irindex=-1;
#endif
#if defined(SD_SPIPINS) || SD_HSPI
  #if !defined(SD_SPIPINS)
    SDSPI.begin();
  #else
    SDSPI.begin(SD_SPIPINS); // SCK, MISO, MOSI
  #endif
#endif

        // --- читаем конфиг из EEPROM ---
  eepromRead(EEPROM_START, store);
  if (store.abuff < 16) store.abuff = 16;
  if (store.btSinkVolume == 0 || store.btSinkVolume > 254) store.btSinkVolume = 80;
  if (store.btSpkVolume == 0 || store.btSpkVolume > 254) store.btSpkVolume = 60;


#ifdef USE_USB_HOST

  sdman.setUSBMode(store.usbHostMode);
#endif
  bootInfo();

  // --- диагностика ---
  BOOTLOG("sizeof(config_t)=%u, EEPROM_START+sizeof=%u, EEPROM_SIZE=%u",
          (unsigned)sizeof(config_t),
          (unsigned)(EEPROM_START + sizeof(config_t)),
          (unsigned)EEPROM_SIZE);
  BOOTLOG("config_set=0x%04X (need 0x10A6), version=%u",
          store.config_set, store.version);

  // --- если подпись/версия не валидны — сбрасываем и ФИКСИРУЕМ в EEPROM ---
  if (store.config_set != 4262 || store.version < 1 || store.version > CONFIG_VERSION) {
    BOOTLOG("Config invalid, applying defaults");
    setDefaults();               // setDefaults сам делает EEPROM.put + commit
  }

while(store.version != CONFIG_VERSION) _setupVersion();
if (store.screensaver6E5CStyle > 3) {
  saveValue(&store.screensaver6E5CStyle, (uint8_t)0);
}
if (store.vuAgcPreset < 1 || store.vuAgcPreset > 3) {
  saveValue(&store.vuAgcPreset, (uint8_t)2);
}
if (store.vuSensitivity < 50 || store.vuSensitivity > 130) {
  saveValue(&store.vuSensitivity, (uint8_t)100);
}


  


  BOOTLOG("CONFIG_VERSION\t%d", store.version);
  store.play_mode = store.play_mode & 0b11;
  if(store.play_mode>1) store.play_mode=PM_WEB;
  _initHW();
  if (!SPIFFS.begin(true)) {
    Serial.println("##[ERROR]#\tSPIFFS Mount Failed");
    return;
  }
  BOOTLOG("SPIFFS mounted");
  emptyFS = _isFSempty();
  if(emptyFS) BOOTLOG("SPIFFS is empty!");
  ssidsCount = 0;
  #if defined(USE_SD) || defined(USE_USB_HOST)
  _SDplaylistFS = getMode()==PM_SDCARD?&sdman:(true?&SPIFFS:_SDplaylistFS);
  #else
  _SDplaylistFS = &SPIFFS;
  #endif
  _bootDone=false;
  setTimeConf();
}

void Config::loadUSBModeEarly(){
  EEPROM.begin(EEPROM_SIZE);
  eepromRead(EEPROM_START, store);
  store.btSourceEnabled = 0;
  if(store.config_set != 4262 || store.version < 1 || store.version > CONFIG_VERSION){
    store.usbHostMode = false;
  }
  EEPROM.end();
}

void Config::setUSBHostMode(bool enabled){
  saveValue(&store.usbHostMode, enabled);
}

void Config::_setupVersion(){
  uint16_t currentVersion = store.version;
  switch(currentVersion){
    case 1:
      saveValue(&store.screensaverEnabled, false);
      saveValue(&store.screensaverTimeout, (uint16_t)20);
      break;
    case 2:
      snprintf(tmpBuf, MDNS_LENGTH, "yoradio-%x", (unsigned int)getChipId());
      saveValue(store.mdnsname, tmpBuf, MDNS_LENGTH);
      saveValue(&store.skipPlaylistUpDown, false);
      break;
    case 3:
      saveValue(&store.screensaverBlank, (uint8_t)0);;
      saveValue(&store.screensaverPlayingEnabled, false);
      saveValue(&store.screensaverPlayingTimeout, (uint16_t)20);
      saveValue(&store.screensaverPlayingBlank, false);
      break;
    case 4:
      saveValue(&store.abuff, (uint16_t)(VS1053_CS==255?7:10));
      saveValue(&store.telnet, true);
      saveValue(&store.watchdog, true);
      saveValue(&store.timeSyncInterval, (uint16_t)60);
      saveValue(&store.timeSyncIntervalRTC, (uint16_t)24);
      saveValue(&store.weatherSyncInterval, (uint16_t)30);
      break;
    case 5:
      if (store.autoStartTime[0] == '\0') {
        saveValue(store.autoStartTime, "", sizeof(store.autoStartTime));
      }
      if (store.autoStopTime[0] == '\0') {
        saveValue(store.autoStopTime, "", sizeof(store.autoStopTime));
      }
      break;
    case 6:
      saveValue(&store.autoTimerEnabled, false);
      saveValue(&store.autoTimerStation, (uint16_t)0);
      break;
    case 7:
      saveValue(&store.autoTimerLastStart, (uint32_t)0);
      saveValue(&store.autoTimerLastStop,  (uint32_t)0);
      break;
    case 8:
      saveValue(&store.autoTimerVolume, (uint8_t)12);
      break;
    case 9:
      saveValue(&store.autoTimerDays, (uint8_t)0x7F);
      break;
    case 10:
      saveValue(&store.autoTimerStopAlways, true);
      break;
    case 11:
      saveValue(&store.autoTimerFadeOutSec, (uint16_t)10);
      break;
    case 12:
#if IR_PIN!=255
      for (uint8_t i = 0; i < 18; i++) store.irActions[i] = i;
#endif
      break;
    case 13:
      saveValue(&store.screensaverPlayingVu, false);
      break;
    case 14:
      saveValue(&store.muteBtDelay, (uint8_t)MUTE_BT_DELAY);
      break;
    case 15:
      saveValue(&store.screensaverVufadespeed, (uint8_t)8);
      break;
    case 16:
      saveValue(&store.screensaverPlaying6E5C, false);
      break;
  case 17:
    saveValue(&store.screensaver6E5CStyle, (uint8_t)0);
    saveValue(&store.vuAgcPreset, (uint8_t)2);
    break;
  case 18:
    saveValue(&store.screensaver6E5CCycleMin, (uint8_t)5);
    break;
  case 19:
    saveValue(&store.lastSdPlaylist, (uint8_t)0);
    break;
  case 20:
    saveValue(&store.vuSensitivity, (uint8_t)100);
    break;
  case 21:
#if IR_PIN!=255
    store.irActionsExtra[0] = IR_SD_PLAYLISTS;
    store.irActionsExtra[1] = IR_SD_PREV;
    store.irActionsExtra[2] = IR_SD_NEXT;
    store.irActionsExtra[3] = IR_SEEK_BACK;
    store.irActionsExtra[4] = IR_SEEK_FORWARD;
    store.irActionsExtra[5] = IR_POWER;
    memset(store.irValuesExtra, 0, sizeof(store.irValuesExtra));
#endif
    break;
  case 22:
    saveValue(&store.autoTimerSource, (uint8_t)0);
    break;
  case 23:
#if IR_PIN!=255
    store.irActionPause = IR_PAUSE;
    memset(store.irValuesExtra[IR_EXTRA_CODE_COUNT - 1], 0,
           sizeof(store.irValuesExtra[IR_EXTRA_CODE_COUNT - 1]));
#endif
    break;
    case 24:
    saveValue(&store.usbHostMode, false);
    break;
  case 25:
#if IR_PIN!=255
    store.irActionBtSource = IR_BT_SOURCE;
    memset(store.irValuesExtra[IR_EXTRA_CODE_COUNT - 1], 0,
           sizeof(store.irValuesExtra[IR_EXTRA_CODE_COUNT - 1]));
#endif
    break;
  }


  currentVersion++;
  saveValue(&store.version, currentVersion);
}
#if !defined(DSP_LCD) && !defined(DSP_OLED) && defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
  extern void startBlankFadeOut();
  extern void startBlankWakeup();
  extern void tickFader();
  extern volatile bool isEyeFadingOut;
  extern volatile bool isEyeFadingIn;
#endif





void Config::changeMode(int newmode, uint8_t sdAttempts){
#if defined(USE_SD) || defined(USE_USB_HOST)
  if(SDC_CS==255 && !config.store.usbHostMode) return;
  if(network.status==SOFT_AP || (display.mode()==LOST && newmode!=PM_WEB && sdman.ready)){
    saveValue(&store.play_mode, static_cast<uint8_t>(PM_SDCARD));
    delay(50);
    ESP.restart();
  }
  const bool pir = player.isRunning();
  const bool switchingFromPlayingSdToWeb =
      getMode() == PM_SDCARD &&
      (pir || player.status() == PLAYING) &&
      (newmode == PM_WEB || newmode < 0 || newmode > MAX_PLAY_MODE);
  if (switchingFromPlayingSdToWeb) {
    player.sendCommand({PR_CHANGE_MODE, PM_WEB});
    return;
  }

#if !defined(DSP_LCD) && !defined(DSP_OLED) && defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
  extern volatile bool pendingSourceChange;
  extern volatile int pendingSourceMode;
  extern volatile uint8_t pendingSourceSdAttempts;
  extern void startPlayerExitTransition();
  if (_bootDone) {
    if (pendingSourceChange) return; // Переход уже идёт
    pendingSourceMode = newmode;
    pendingSourceSdAttempts = sdAttempts;
    pendingSourceChange = true;
    startPlayerExitTransition(); // Мгновенно запускаем плавное гашение и НЕ блокируем поток!
    return;
  }
#endif
  executePendingChangeMode(newmode, sdAttempts);
#endif
}

void Config::executePendingChangeMode(int newmode, uint8_t sdAttempts){
#if defined(USE_SD) || defined(USE_USB_HOST)
  bool wasBluetooth = false;
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  wasBluetooth = bluetoothActive;
  if(wasBluetooth) setBluetoothMode(false);
#endif
  bool pir = player.isRunning();
  if(getMode()==PM_SDCARD && pir) {
    sdResumePos = player.getAudioFilePosition();
  }

  if(!sdman.ready && newmode!=PM_WEB) {
    if(!sdman.start(sdAttempts)){
      Serial.println("##[ERROR]#\tSD Not Found");
      netserver.requestOnChange(GETPLAYERMODE, 0);
      sdman.stop();
#if !defined(DSP_LCD) && !defined(DSP_OLED) && defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
      extern void confirmEyeDrawn();
      if (_bootDone) confirmEyeDrawn();
#endif
      return;
    }
  }
  if(newmode<0||newmode>MAX_PLAY_MODE){
    store.play_mode++;
    if(getMode() > MAX_PLAY_MODE) store.play_mode=0;
  }else{
    store.play_mode=(playMode_e)newmode;
  }
  sdPlaylistSelectMode = false;
  saveValue(&store.play_mode, store.play_mode, true, true);
  _SDplaylistFS = getMode()==PM_SDCARD?&sdman:(true?&SPIFFS:_SDplaylistFS);
  if(getMode()==PM_SDCARD){
    if(pir) player.sendCommand({PR_STOP, 0});
    display.putRequest(NEWMODE, SDCHANGE);
    #ifdef NETSERVER_LOOP1
    while(display.mode()!=SDCHANGE)
      delay(10);
    #endif
    delay(50);
  }
  if(getMode()==PM_WEB) {
    if(network.status==SDREADY && sdman.ready) ESP.restart();
    sdman.stop();
  }
    if(!_bootDone) return;
  initPlaylistMode();
  if (pir) {
    player.sendCommand({PR_PLAY, getMode()==PM_WEB?store.lastStation:store.lastSdStation});
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
    if (btBridge.isSource()) {
      uint32_t sr = player.getSampleRate();
      if (sr < 8000 || sr > 96000) sr = 44100;
      btBridge.sendI2SFormat(sr, 32, 2);
    }
#endif
  }
  
  netserver.requestOnChange(GETINDEX, 0);

  screensaverTicks = SCREENSAVERSTARTUPDELAY; screensaverPlayingTicks = SCREENSAVERSTARTUPDELAY;
  display.resetQueue();
  display.putRequest(NEWMODE, PLAYER);
  display.putRequest(NEWSTATION);
#if !defined(DSP_LCD) && !defined(DSP_OLED) && defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
  extern void confirmEyeDrawn();
  const uint32_t drawWaitStart = millis();
  while (display.mode() != PLAYER && (millis() - drawWaitStart) < 1000UL) {
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  vTaskDelay(pdMS_TO_TICKS(80));
  confirmEyeDrawn(); // Запускаем точно такой же плавный розжиг, как после аналоговых часов!
#endif
#endif
}



static bool s_wasPlayingBeforeBt = false;
static bool s_btOffSent = false;
static uint8_t s_savedRadioVolume = 255;
static uint8_t s_pendingRadioFadeVol = 255;
static bool s_btSpeakerVolumeActive = false;


void Config::onBtSpeakerActiveChanged(bool active) {
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  if (bluetoothActive) {
    s_btSpeakerVolumeActive = false;
    return;
  }
  if (s_btSpeakerVolumeActive == active) return;
  s_btSpeakerVolumeActive = active;
  if (active) {
    // Сохраняем громкость встроенного динамика
    s_savedRadioVolume = store.volume;
    uint8_t spkVol = (store.btSpkVolume > 0 && store.btSpkVolume <= 254) ? store.btSpkVolume : 60;
    if (player.isRunning()) {
      // Без прыжка вверх: сразу ставим 0 и запускаем плавный подъём до spkVol
      player.snapVolumeZero();
      setVolume(0);
      btBridge.triggerSourceFadeInTo(spkVol);
    } else {
      setVolume(spkVol);
    }
  } else {
    // Запоминаем громкость колонки и плавно возвращаем громкость встроенного динамика
    store.btSpkVolume = store.volume;
    saveConfig();
    if (s_savedRadioVolume != 255) {
      uint8_t targetRadioVol = s_savedRadioVolume;
      s_savedRadioVolume = 255;
      if (player.isRunning()) {
        player.snapVolumeZero();
        setVolume(0);
        btBridge.triggerFadeInTo(targetRadioVol);
      } else {
        setVolume(targetRadioVol);
        player.setVol(targetRadioVol);
      }
    }
  }
#else
  (void)active;
#endif
}


void Config::setBluetoothMode(bool active){
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  if(bluetoothActive == active) return;
  player.setOutputPins(false, active);
  if(active) {
    if (s_btSpeakerVolumeActive) {
      store.btSpkVolume = store.volume;
      s_btSpeakerVolumeActive = false;
    } else {
      s_savedRadioVolume = store.volume;
    }
    uint8_t sinkVol = (store.btSinkVolume > 0 && store.btSinkVolume <= 254) ? store.btSinkVolume : 80;
    setVolume(sinkVol);
    s_wasPlayingBeforeBt = player.isRunning() || (config.store.smartstart == 1);
    memset(station.title, 0, BUFLEN);
    player.sendCommand({PR_STOP_BT, 0});
    } else {
    store.btSinkVolume = store.volume;
    saveConfig();
    s_wasPlayingBeforeBt = player.isRunning() || (config.store.smartstart == 1) || s_wasPlayingBeforeBt;
    if (s_savedRadioVolume != 255) {
      if (s_wasPlayingBeforeBt) {
        s_pendingRadioFadeVol = s_savedRadioVolume;
        player.snapVolumeZero();
        setVolume(0);
      } else {
        setVolume(s_savedRadioVolume);
      }
      s_savedRadioVolume = 255;
    }

    s_btOffSent = false;

    if (btBridge.state().status.play == JBT_PLAY_PLAYING) {
      btBridge.sendKey(JBT_KEY_PAUSE);
    }
    if (MUTE_PIN != 255) {
      const bool muteLevel = MUTE_LOCK ? !MUTE_VAL : MUTE_VAL;
      digitalWrite(MUTE_PIN, muteLevel);
    }
    setTitle(s_wasPlayingBeforeBt ? LANG::const_PlConnect : LANG::const_PlStopped);
  }


  bluetoothActive = active;
  _bluetoothTransitionStart = millis();
  _bluetoothTransition = active ? BT_ENABLE_PENDING : BT_DISABLE_PENDING;
  display.resetQueue();
  display.putRequest(NEWMODE, active ? BLUETOOTH : PLAYER);
  netserver.requestOnChange(GETPLAYERMODE, 0);
#else
  (void)active;
#endif
}

void Config::loopBluetooth(){
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  btBridge.loop();

  const bluetoothTransition_e transition = _bluetoothTransition;

  if(transition == BT_IDLE) return;

  if(MUTE_PIN != 255) {
    const bool muteLevel = MUTE_LOCK ? !MUTE_VAL : MUTE_VAL;
    digitalWrite(MUTE_PIN, muteLevel);
  }

  const uint32_t elapsed = (uint32_t)(millis() - _bluetoothTransitionStart);

  if (transition == BT_ENABLE_PENDING) {
    if (elapsed < 150UL) return;
    btBridge.setMode(JBT_MODE_SINK);
    _bluetoothTransition = BT_IDLE;
    } else if (transition == BT_DISABLE_PENDING) {
    if (!s_btOffSent && elapsed >= 120UL) {
      btBridge.setMode(store.btSourceEnabled ? JBT_MODE_SOURCE : JBT_MODE_OFF);
      s_btOffSent = true;
    }
        if (elapsed < 320UL) return;
    player.sendCommand({PR_RESTORE_I2S, 0});
    if (s_wasPlayingBeforeBt) {
      uint8_t fadeTarget = (s_pendingRadioFadeVol != 255) ? s_pendingRadioFadeVol : store.volume;
      s_pendingRadioFadeVol = 255;
      player.snapVolumeZero();
      setVolume(0);
      player.sendCommand({PR_PLAY, lastStation()});
      btBridge.triggerFadeInTo(fadeTarget);
    } else {
      s_pendingRadioFadeVol = 255;
      player.setVol(store.volume);
      if (MUTE_PIN != 255) {
        digitalWrite(MUTE_PIN, MUTE_LOCK ? !MUTE_VAL : MUTE_VAL);
      }
    }

    if (store.btSourceEnabled) {
      uint32_t sr = player.getSampleRate();
      if (sr < 8000 || sr > 96000) sr = 44100;
      btBridge.sendI2SFormat(sr, 32, 2);
    }
    _bluetoothTransition = BT_IDLE;
  }

#endif
}




bool Config::bluetoothPinReady() const {
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  return bluetoothActive && _bluetoothTransition != BT_ENABLE_PENDING;
#else
  return false;
#endif
}

void Config::toggleBluetooth(){
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  if(!bluetoothActive){
    setBluetoothMode(true);
    return;
  }
#if defined(USE_SD) || defined(USE_USB_HOST)
  if(getMode() != PM_WEB) {
    store.play_mode = PM_WEB;
    saveValue(&store.play_mode, (uint8_t)PM_WEB, true, true);
    sdPlaylistSelectMode = false;
    _SDplaylistFS = &SPIFFS;
    if (sdman.ready) sdman.stop();
    initPlaylistMode();
    display.putRequest(NEWSTATION);
  }
#endif
  setBluetoothMode(false);
  netserver.requestOnChange(GETINDEX, 0);
  netserver.requestOnChange(GETPLAYERMODE, 0);
#endif
}


void Config::cycleSource(){
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  if(bluetoothActive){
    toggleBluetooth();
    return;
  }
#if defined(USE_SD) || defined(USE_USB_HOST)
  if(getMode() == PM_WEB){
    // Проверяем наличие SD-карты ДО запуска асинхронного перехода changeMode(),
    // иначе отложенный executePendingChangeMode() через 1 секунду выключит Bluetooth!
    if (SDC_CS != 255 && (sdman.ready || sdman.start(1))) {
      changeMode(PM_SDCARD, 1);
      return;
    }
    toggleBluetooth();
    return;
  }
#endif
  toggleBluetooth();
#else
#if defined(USE_SD) || defined(USE_USB_HOST)
  changeMode();
#endif
#endif
}




bool Config::initSDPlaylist(bool forceReindex) {
  sdPlaylistSelectMode = false;
#if defined(USE_SD) || defined(USE_USB_HOST)
  bool needsIndex = forceReindex ||
      !sdman.exists(SD_PLAYLISTS_LIST) ||
      !sdman.exists(SD_PLAYLISTS_INDEX);
  if (!needsIndex) {
    File list = sdman.open(SD_PLAYLISTS_LIST, "r");
    File index = sdman.open(SD_PLAYLISTS_INDEX, "r");
    needsIndex = !list || !index || list.size() == 0 || index.size() == 0;
    if (list) list.close();
    if (index) index.close();
  }
  if (needsIndex && !sdman.indexSDPlaylists()) return false;

  const uint16_t count = sdman.playlistCount();
  if (count == 0) return false;
  snprintf(_realIndexPath, sizeof(_realIndexPath), SD_PLAYLISTS_DIR "/pl_%u.idx", store.lastSdPlaylist);
  if (store.lastSdPlaylist >= count || !sdman.exists(_realIndexPath)) {
    saveValue(&store.lastSdPlaylist, (uint8_t)0);
    saveValue(&store.lastSdStation, (uint16_t)1);
    sdResumePos = 0;
  }
  snprintf(_realIndexPath, sizeof(_realIndexPath), SD_PLAYLISTS_DIR "/pl_%u.idx", store.lastSdPlaylist);
  uint16_t trackCount = 0;
  File idxFile = sdman.open(_realIndexPath, "r");
  if (idxFile) {
    trackCount = idxFile.size() / sizeof(uint32_t);
    idxFile.close();
  }
  if (store.lastSdStation == 0 || store.lastSdStation > trackCount) {
    saveValue(&store.lastSdStation, (uint16_t)(trackCount ? 1 : 0));
    sdResumePos = 0;
  }
  return true;
#else
  (void)forceReindex;
  return false;
#endif
}



bool Config::spiffsCleanup(){
  bool ret = (SPIFFS.exists(PLAYLIST_SD_PATH)) || (SPIFFS.exists(INDEX_SD_PATH)) || (SPIFFS.exists(INDEX_PATH));
  if(SPIFFS.exists(PLAYLIST_SD_PATH)) SPIFFS.remove(PLAYLIST_SD_PATH);
  if(SPIFFS.exists(INDEX_SD_PATH)) SPIFFS.remove(INDEX_SD_PATH);
  if(SPIFFS.exists(INDEX_PATH)) SPIFFS.remove(INDEX_PATH);
  return ret;
}

void Config::waitConnection(){
#if I2S_DOUT==255
  return;
#endif
  while(!player.connproc) vTaskDelay(50);
  vTaskDelay(500);
}

char * Config::ipToStr(IPAddress ip){
  snprintf(ipBuf, 16, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  return ipBuf;
}
bool Config::prepareForPlaying(uint16_t stationId, bool wakeDisplay){
  if (wakeDisplay) {
    #if BRIGHTNESS_PIN!=255
      extern volatile bool isEyeFadingOut;
      extern volatile bool isEyeFadingIn;
      if (!isEyeFadingOut && !isEyeFadingIn) {
        if (!store.faderon) {
          setDspOn(1);            // мгновенно, если fader выключен
        } else {
          display.wakeup();       // только разбудить, яркость — через fader
        }
      }
    #else
      setDspOn(1);
    #endif
    screensaverTicks=SCREENSAVERSTARTUPDELAY;
    screensaverPlayingTicks=SCREENSAVERSTARTUPDELAY;
  }

  vuThreshold = 0;
  if(getMode()!=PM_SDCARD) {
    display.putRequest(PSTOP, 1);
  }
  
  if(!loadStation(stationId)) return false;
  setTitle(getMode()==PM_WEB?LANG::const_PlConnect:"[next track]");
  station.bitrate=0;
  setBitrateFormat(BF_UNKNOWN);
  display.putRequest(DBITRATE);
  display.putRequest(NEWSTATION);
  if (wakeDisplay) display.putRequest(NEWMODE, PLAYER);
  netserver.requestOnChange(STATION, 0);
  netserver.requestOnChange(MODE, 0);
  netserver.loop();
  netserver.loop();
  if(store.smartstart!=2)
    setSmartStart(0);
  return true;
}
void Config::configPostPlaying(uint16_t stationId){
  if(getMode()==PM_SDCARD) {
    
    saveValue(&store.lastSdStation, stationId);
  }
  if(store.smartstart!=2) setSmartStart(1);
  netserver.requestOnChange(MODE, 0);
  display.putRequest(PSTART, 1);
}
void Config::initPlaylistMode(){
  uint16_t _lastStation = 0;
  uint16_t cs = playlistLength();
  #if defined(USE_SD) || defined(USE_USB_HOST)

    if(getMode()==PM_SDCARD){
      if(!sdman.start()){
        store.play_mode=PM_WEB;
        Serial.println("SD Mount Failed");
        changeMode(PM_WEB);
        _lastStation = store.lastStation;
      }else{
        if(_bootDone) Serial.println("SD Mounted"); else BOOTLOG("SD Mounted");
          if(_bootDone) Serial.println("Waiting for SD card indexing..."); else BOOTLOG("Waiting for SD card indexing...");
          initSDPlaylist();
          if(_bootDone) Serial.println("done"); else BOOTLOG("done");
          cs = playlistLength();
          _lastStation = store.lastSdStation;
          
          if(_lastStation>cs && cs>0){
            _lastStation=1;
          }
          if(_lastStation==0 && cs>0) _lastStation = 1;
      }
    }else{
      Serial.println("done");
      _lastStation = store.lastStation;
    }
  #else
    store.play_mode=PM_WEB;
    _lastStation = store.lastStation;
  #endif
  if(getMode()==PM_WEB && !emptyFS) initPlaylist();
  log_i("%d" ,_lastStation);
  if (_lastStation == 0 && cs > 0) _lastStation = 1;
  lastStation(_lastStation);
  saveValue(&store.play_mode, store.play_mode, true, true);
  _bootDone = true;
  loadStation(_lastStation);
}

void Config::_initHW(){
  loadTheme();
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  btBridge.init();
#endif
  #if IR_PIN!=255



  eepromRead(EEPROM_START_IR, ircodes);
  if(ircodes.ir_set!=4224){
    ircodes.ir_set=4224;
    memset(ircodes.irVals, 0, sizeof(ircodes.irVals));
  }
  #endif
  #if BRIGHTNESS_PIN!=255
    pinMode(BRIGHTNESS_PIN, OUTPUT);
    setBrightness(false);
  #endif
}

uint16_t Config::color565(uint8_t r, uint8_t g, uint8_t b)
{
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

void Config::loadTheme(){
  theme.background    = color565(COLOR_BACKGROUND);
  theme.meta          = color565(COLOR_STATION_NAME);
  theme.metabg        = color565(COLOR_STATION_BG);
  theme.metafill      = color565(COLOR_STATION_FILL);
  theme.title1        = color565(COLOR_SNG_TITLE_1);
  theme.title2        = color565(COLOR_SNG_TITLE_2);
  theme.digit         = color565(COLOR_DIGITS);
  theme.div           = color565(COLOR_DIVIDER);
  theme.weather       = color565(COLOR_WEATHER);
  theme.vumax         = color565(COLOR_VU_MAX);
  theme.vumid         = color565(COLOR_VU_MID);
  theme.vumin         = color565(COLOR_VU_MIN);
  theme.clock         = color565(COLOR_CLOCK);
  theme.clockbg       = color565(COLOR_CLOCK_BG);
  theme.seconds       = color565(COLOR_SECONDS);
  theme.dow           = color565(COLOR_DAY_OF_W);
  theme.date          = color565(COLOR_DATE);
  theme.heap          = color565(COLOR_HEAP);
  theme.buffer        = color565(COLOR_BUFFER);
  theme.ip            = color565(COLOR_IP);
  theme.vol           = color565(COLOR_VOLUME_VALUE);
  theme.rssi          = color565(COLOR_RSSI);
  theme.bitrate       = color565(COLOR_BITRATE);
  theme.volbarout     = color565(COLOR_VOLBAR_OUT);
  theme.volbarin      = color565(COLOR_VOLBAR_IN);
  theme.plcurrent     = color565(COLOR_PL_CURRENT);
  theme.plcurrentbg   = color565(COLOR_PL_CURRENT_BG);
  theme.plcurrentfill = color565(COLOR_PL_CURRENT_FILL);
  theme.playlist[0]   = color565(COLOR_PLAYLIST_0);
  theme.playlist[1]   = color565(COLOR_PLAYLIST_1);
  theme.playlist[2]   = color565(COLOR_PLAYLIST_2);
  theme.playlist[3]   = color565(COLOR_PLAYLIST_3);
  theme.playlist[4]   = color565(COLOR_PLAYLIST_4);
  theme.cpu          = color565(COLOR_CPU);
  #include "../displays/tools/tftinverttitle.h"
}

template <class T> int Config::eepromWrite(int ee, const T& value) {
  const uint8_t* p = (const uint8_t*)(const void*)&value;
  int i;
  for (i = 0; i < sizeof(value); i++)
    EEPROM.write(ee++, *p++);
  EEPROM.commit();
  return i;
}

template <class T> int Config::eepromRead(int ee, T& value) {
  uint8_t* p = (uint8_t*)(void*)&value;
  int i;
  for (i = 0; i < sizeof(value); i++)
    *p++ = EEPROM.read(ee++);
  return i;
}

void Config::reset(){
  setDefaults();      // setDefaults сам делает EEPROM.put + commit
  delay(500);
  ESP.restart();
}

void Config::enableScreensaver(bool val){
  saveValue(&store.screensaverEnabled, val);
#ifndef DSP_LCD
  display.putRequest(NEWMODE, PLAYER);
#endif
}
void Config::setScreensaverTimeout(uint16_t val){
  val=constrain(val,5,65520);
  saveValue(&store.screensaverTimeout, val);
#ifndef DSP_LCD
  display.putRequest(NEWMODE, PLAYER);
#endif
}
#if !defined(DSP_LCD) && !defined(DSP_OLED) && defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
  extern uint8_t current_bl;
  extern volatile uint8_t eyeFadeInTargetBl;
  extern void startFaderWakeup(uint8_t targetBl);
#endif

void Config::setScreensaverBlank(uint8_t val){
  if (val > 2) val = 0;
  saveValue(&store.screensaverBlank, val);
#ifndef DSP_LCD
  display.putRequest(NEWMODE, PLAYER);
#endif
}

void Config::setScreensaverStopType(uint8_t val){
  if (val > 3) val = 0;
  const bool newEnabled = (val > 0);
  const uint8_t newBlankMode = (val > 0) ? (val - 1) : 0; // 0: Digital, 1: Analog, 2: Blank

#ifndef DSP_LCD
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  const bool btPlaying = bluetoothActive &&
                         (btBridge.state().status.play == JBT_PLAY_PLAYING || btBridge.isAudioActive());
#else
  const bool btPlaying = false;
#endif
  const bool isStoppedNow = !player.isRunning() && !player.isPaused() && !btPlaying;
  const bool activeInStopScreensaver = isStoppedNow &&
      (isScreensaver || display.mode() == SCREENSAVER || display.mode() == SCREENBLANK);

  // Сценарий А: Был Выключен (0) -> Выбрали активный режим (1, 2 или 3)
  if (!activeInStopScreensaver) {
    saveValue(&store.screensaverEnabled, newEnabled, false);
    saveValue(&store.screensaverBlank, newBlankMode, true);
    if (isStoppedNow && newEnabled) {
      screensaverTicks = SCREENSAVERSTARTUPDELAY;
    }
    return;
  }

  // Сценарий Д: Был активен любой скринсейвер (1..3) -> Выбрали Выключен (0)
  if (!newEnabled) {
    saveValue(&store.screensaverEnabled, false, false);
    saveValue(&store.screensaverBlank, (uint8_t)0, true);
    screensaverTicks = SCREENSAVERSTARTUPDELAY;
    display.putRequest(NEWMODE, bluetoothActive ? BLUETOOTH : PLAYER);
    return;
  }


  // Сценарии Б, В, Г: Переключение между Digital (1), Analog (2) и Blank (3) на лету
  isScreensaver = false;
  saveValue(&store.screensaverEnabled, true, false);
  saveValue(&store.screensaverBlank, newBlankMode, true);
  screensaverTicks = SCREENSAVERSTARTUPDELAY;

  #if !defined(DSP_OLED) && defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
    if (newBlankMode != 2) {
      const uint8_t fullBr = map(store.brightness, 0, 100, 0, 255);
      eyeFadeInTargetBl = store.faderon ? store.fadermin : fullBr;
    }
  #endif

  const displayMode_e targetMode = (newBlankMode == 2) ? SCREENBLANK : SCREENSAVER;
  display.putRequest(NEWMODE, targetMode);
#else
  saveValue(&store.screensaverEnabled, newEnabled, false);
  saveValue(&store.screensaverBlank, newBlankMode, true);
  display.putRequest(NEWMODE, newEnabled ? (newBlankMode == 2 ? SCREENBLANK : SCREENSAVER) : PLAYER);
#endif
}


void Config::setScreensaverPlayingEnabled(bool val){

  saveValue(&store.screensaverPlayingEnabled, val);
#ifndef DSP_LCD
  display.putRequest(NEWMODE, PLAYER);
#endif
}
void Config::setScreensaverPlayingTimeout(uint16_t val){
  val=constrain(val,1,1080);
  config.saveValue(&config.store.screensaverPlayingTimeout, val);
#ifndef DSP_LCD
  display.putRequest(NEWMODE, PLAYER);
#endif
}
void Config::setScreensaverPlayingBlank(bool val){
  saveValue(&store.screensaverPlayingBlank, val);
#ifndef DSP_LCD
  display.putRequest(NEWMODE, PLAYER);
#endif
}

void Config::setScreensaverPlayingVu(bool val){
  saveValue(&store.screensaverPlayingVu, val);
#ifndef DSP_LCD
  display.putRequest(NEWMODE, PLAYER);
#endif
}

void Config::setScreensaverPlaying6E5C(bool val){

#ifndef DSP_LCD
  if (isScreensaver) {
    isScreensaver = false;
    screensaverPlayingTicks = 0;
    display.putRequest(NEWMODE, PLAYER);
  }
#endif
  saveValue(&store.screensaverPlaying6E5C, val);
#ifndef DSP_LCD
  if (display.mode() != PLAYER) {
    display.putRequest(NEWMODE, PLAYER);
  }
#endif
}



extern void trigger6E5CStyleMorph(uint8_t targetStyle);

void Config::setScreensaver6E5CStyle(uint8_t val){
  if (val > 3) val = 0;
#ifndef DSP_LCD
  const bool inEyeNow = (display.mode() == SCREENSAVER) &&
      store.screensaverPlayingVu &&
      store.screensaverPlaying6E5C;
  if (inEyeNow) {
    trigger6E5CStyleMorph(val);
  }
#endif
  saveValue(&store.screensaver6E5CStyle, val);
#ifndef DSP_LCD
  if (!inEyeNow) {
    display.putRequest(NEWMODE, bluetoothActive ? BLUETOOTH : PLAYER);
  }
#endif
}

void Config::setScreensaverVuType(uint8_t val){
  if (val > 4) val = 0;
  const bool newEnabled = (val > 0);
  const bool useVu      = (val == 2 || val == 3);
  const bool use6E5C    = (val == 3);
  const bool useBlank   = (val == 4);

#ifndef DSP_LCD
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  const bool btPlaying = bluetoothActive &&
                         (btBridge.state().status.play == JBT_PLAY_PLAYING || btBridge.isAudioActive());
#else
  const bool btPlaying = false;
#endif
  const bool activePlayOrPause = player.isRunning() || player.isPaused() || btPlaying;
  const bool activeInPlayingScreensaver = activePlayOrPause &&
      (isScreensaver || display.mode() == SCREENSAVER || display.mode() == SCREENBLANK);

  // Сценарий А: Не в активном скринсейвере воспроизведения -> сохраняем и перезапускаем таймер
  if (!activeInPlayingScreensaver) {
    saveValue(&store.screensaverPlayingEnabled, newEnabled, false);
    saveValue(&store.screensaverPlayingVu, useVu, false);
    saveValue(&store.screensaverPlaying6E5C, use6E5C, false);
    saveValue(&store.screensaverPlayingBlank, useBlank, true);
    if (activePlayOrPause && newEnabled) {
      screensaverPlayingTicks = SCREENSAVERSTARTUPDELAY;
    }
    return;
  }

  // Сценарий Д: Был активен скринсейвер (1..4) -> Выбрали Disabled (0)
  if (!newEnabled) {
    saveValue(&store.screensaverPlayingEnabled, false, false);
    saveValue(&store.screensaverPlayingVu, false, false);
    saveValue(&store.screensaverPlaying6E5C, false, false);
    saveValue(&store.screensaverPlayingBlank, false, true);
    screensaverPlayingTicks = SCREENSAVERSTARTUPDELAY;
    display.putRequest(NEWMODE, bluetoothActive ? BLUETOOTH : PLAYER);
    return;
  }


  // Сценарии Б, В, Г: Смена типа скринсейвера на лету (1..4) через угасание -> перерисовку -> розжиг
    #if !defined(DSP_LCD) && !defined(DSP_OLED) && defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
  extern volatile bool eyeReadyToDraw;
  extern uint8_t current_bl;
  if (_bootDone) {
    startBlankFadeOut();
    const uint32_t fadeWaitStart = millis();
    while (isEyeFadingOut && (millis() - fadeWaitStart) < 3000UL) {
      tickFader();
      vTaskDelay(pdMS_TO_TICKS(5));
    }
    // Фиксируем полную темноту на всё время монтирования и индексации SD-карты
    isEyeFadingOut = false;
    eyeReadyToDraw = true;
    current_bl = 0;
    analogWrite(BRIGHTNESS_PIN, 0);
  }
#endif



  isScreensaver = false;
  saveValue(&store.screensaverPlayingEnabled, true, false);
  saveValue(&store.screensaverPlayingVu, useVu, false);
  saveValue(&store.screensaverPlaying6E5C, use6E5C, false);
  saveValue(&store.screensaverPlayingBlank, useBlank, true);

  screensaverPlayingTicks = SCREENSAVERSTARTUPDELAY;
  display.putRequest(NEWMODE, useBlank ? SCREENBLANK : SCREENSAVER);
  vTaskDelay(pdMS_TO_TICKS(80));

  #if !defined(DSP_OLED) && defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
    if (!useBlank) {
      const uint8_t fullBr = map(store.brightness, 0, 100, 0, 255);
      // Для VU и 6E5C розжиг идёт до полной яркости fullBr, для цифровых часов — до fadermin (если включён фейдер)
      const uint8_t targetBl = (useVu || !store.faderon) ? fullBr : store.fadermin;
      startFaderWakeup(targetBl);
    } else {
      analogWrite(BRIGHTNESS_PIN, 0);
    }
  #endif
#else
  saveValue(&store.screensaverPlayingEnabled, newEnabled, false);
  saveValue(&store.screensaverPlayingVu, useVu, false);
  saveValue(&store.screensaverPlaying6E5C, use6E5C, false);
  saveValue(&store.screensaverPlayingBlank, useBlank, true);
  display.putRequest(NEWMODE, newEnabled ? (useBlank ? SCREENBLANK : SCREENSAVER) : PLAYER);
#endif
}



void Config::setAutoTimerSource(uint8_t val){
  if (val > 2) val = 0;
  saveValue(&store.autoTimerSource, val, true, true);
}





// === FIX: setSntpOne сохраняет значение ВСЕГДА (в т.ч. пустое) ===
void Config::setSntpOne(const char *val){
  bool tzdone = false;
  if (strlen(val) > 0 && strlen(store.sntp2) > 0) {
    configTime(store.tzHour * 3600 + store.tzMin * 60, getTimezoneOffset(), val, store.sntp2);
    tzdone = true;
  } else if (strlen(val) > 0) {
    configTime(store.tzHour * 3600 + store.tzMin * 60, getTimezoneOffset(), val);
    tzdone = true;
  }
  if (tzdone) {
    timekeeper.forceTimeSync = true;
  }
  saveValue(config.store.sntp1, val, 35);
}

// === FIX: новый сеттер для второго NTP-сервера ===
void Config::setSntpTwo(const char *val){
  bool tzdone = false;
  if (strlen(val) > 0 && strlen(store.sntp1) > 0) {
    configTime(store.tzHour * 3600 + store.tzMin * 60, getTimezoneOffset(), store.sntp1, val);
    tzdone = true;
  } else if (strlen(val) > 0) {
    configTime(store.tzHour * 3600 + store.tzMin * 60, getTimezoneOffset(), val);
    tzdone = true;
  }
  if (tzdone) {
    timekeeper.forceTimeSync = true;
  }
  saveValue(config.store.sntp2, val, 35);
}

void Config::setShowweather(bool val){
  config.saveValue(&config.store.showweather, val);
  timekeeper.forceWeather = true;
  display.putRequest(SHOWWEATHER);
}
void Config::setWeatherKey(const char *val){
  saveValue(store.weatherkey, val, WEATHERKEY_LENGTH);
  display.putRequest(NEWMODE, CLEAR);
  display.putRequest(NEWMODE, PLAYER);



  
}
void Config::setSDpos(uint32_t val){
  if (getMode()==PM_SDCARD){
    sdResumePos = 0;
    if(!player.isRunning()){
      player.setResumeFilePos(val-player.sd_min);
      player.sendCommand({PR_PLAY, config.store.lastSdStation});
    }else{
      player.setAudioFilePosition(val-player.sd_min);
    }
  }
}
#if IR_PIN!=255
void Config::setIrBtn(int val){
  irindex = val;
  netserver.irRecordEnable = (irindex >= 0);
  irchck = 0;
  netserver.irValsToWs();
  if (irindex < 0) saveIR();
}

uint64_t Config::irCode(uint8_t button, uint8_t slot) const {
  if (button < IR_CODE_BASE_COUNT) return ircodes.irVals[button][slot];
  return store.irValuesExtra[button - IR_CODE_BASE_COUNT][slot];
}

void Config::setIrCode(uint8_t button, uint8_t slot, uint64_t value) {
  if (button < IR_CODE_BASE_COUNT) {
    ircodes.irVals[button][slot] = value;
  } else {
    store.irValuesExtra[button - IR_CODE_BASE_COUNT][slot] = value;
  }
}

uint8_t Config::irAction(uint8_t button) const {
  if (button < IR_LEGACY_BUTTON_COUNT) return store.irActions[button];
  if (button == IR_BT_SOURCE) return IR_BT_SOURCE; // Жёстко зафиксированная функция кнопки 25
  if (button == IR_PAUSE) return store.irActionPause;
  return store.irActionsExtra[button - IR_LEGACY_BUTTON_COUNT];
}

void Config::setIrAction(uint8_t button, uint8_t action) {
  if (button == IR_BT_SOURCE) {
    saveValue(&store.irActionBtSource, (uint8_t)IR_BT_SOURCE);
    return;
  }
  if (button < IR_LEGACY_BUTTON_COUNT) {
    saveValue(&store.irActions[button], action);
  } else if (button == IR_PAUSE) {
    saveValue(&store.irActionPause, action);
  } else {
    saveValue(&store.irActionsExtra[button - IR_LEGACY_BUTTON_COUNT], action);
  }
}

#endif
void Config::resetSystem(const char *val, uint8_t clientId){
  if (strcmp(val, "system") == 0) {
    saveValue(&store.vuAgcPreset, (uint8_t)2, false);
    saveValue(&store.smartstart, (uint8_t)2, false);
    saveValue(&store.audioinfo, false, false);
    saveValue(&store.vumeter, false, false);
    
    saveValue(&store.softapdelay, (uint8_t)0, false);
    saveValue(&store.abuff, (uint16_t)(VS1053_CS==255?7:10), false);
    saveValue(&store.telnet, true);
    saveValue(&store.watchdog, true);
    saveValue(&store.muteBtDelay, (uint8_t)MUTE_BT_DELAY);
    snprintf(store.mdnsname, MDNS_LENGTH, "yoradio-%x", (unsigned int)getChipId());
    saveValue(store.mdnsname, store.mdnsname, MDNS_LENGTH, true, true);
    display.putRequest(NEWMODE, CLEAR); display.putRequest(NEWMODE, PLAYER);
    netserver.requestOnChange(GETSYSTEM, clientId);
    return;
  }

   if (strcmp(val, "screen") == 0) {
	   saveValue(&store.vufadespeed, (uint8_t)8, false);
    saveValue(&store.screensaverPlaying6E5C, false, false);
    saveValue(&store.screensaver6E5CStyle, (uint8_t)0, false);
    saveValue(&store.screensaver6E5CCycleMin, (uint8_t)5, false);
    saveValue(&store.screensaverVufadespeed, (uint8_t)8, false);
    saveValue(&store.vuSensitivity, (uint8_t)100, false);


    saveValue(&store.flipscreen, false, false);
    display.flip();
    saveValue(&store.invertdisplay, false, false);
    display.invert();
    saveValue(&store.dspon, true, false);
    store.brightness = 100;
    setBrightness(false);
    saveValue(&store.contrast, (uint8_t)55, false);
    display.setContrast();
    saveValue(&store.numplaylist, false);
    saveValue(&store.screensaverEnabled, false);
    saveValue(&store.screensaverTimeout, (uint16_t)20);
    saveValue(&store.screensaverBlank, (uint8_t)0);
    saveValue(&store.screensaverPlayingEnabled, false);
    saveValue(&store.screensaverPlayingTimeout, (uint16_t)20);
    saveValue(&store.screensaverPlayingBlank, false);
    saveValue(&store.screensaverPlayingVu, false);
    saveValue(&store.faderon, false);
    saveValue(&store.fadermin, (uint8_t)2);
    saveValue(&store.fadertimeout, (uint16_t)60);
    display.putRequest(NEWMODE, CLEAR); display.putRequest(NEWMODE, PLAYER);
    netserver.requestOnChange(GETSCREEN, clientId);
    return;
  }
  if (strcmp(val, "timezone") == 0) {
    saveValue(&store.tzHour, (int8_t)3, false);
    saveValue(&store.tzMin, (int8_t)0, false);
    saveValue(store.sntp1, "ntp1.ntp-servers.net", 35, false);
    saveValue(store.sntp2, "2.ru.pool.ntp.org", 35);
    saveValue(&store.timeSyncInterval, (uint16_t)60);
    saveValue(&store.timeSyncIntervalRTC, (uint16_t)24);
    configTime(store.tzHour * 3600 + store.tzMin * 60, getTimezoneOffset(), store.sntp1, store.sntp2);
    timekeeper.forceTimeSync = true;
    netserver.requestOnChange(GETTIMEZONE, clientId);
    return;
  }
  if (strcmp(val, "weather") == 0) {
    saveValue(&store.showweather, false, false);
    saveValue(store.weatherlat, "55.7512", 10, false);
    saveValue(store.weatherlon, "37.6184", 10, false);
    saveValue(&store.grndlevel, (uint16_t)GRND_HEIGHT, false);
    saveValue(store.weatherkey, "", WEATHERKEY_LENGTH);
    saveValue(&store.weatherSyncInterval, (uint16_t)30);
    display.putRequest(NEWMODE, CLEAR); display.putRequest(NEWMODE, PLAYER);
    netserver.requestOnChange(GETWEATHER, clientId);
    return;
  }
  if (strcmp(val, "controls") == 0) {
    saveValue(&store.volsteps, (uint8_t)1, false);
    saveValue(&store.fliptouch, false, false);
    saveValue(&store.dbgtouch, false, false);
    saveValue(&store.skipPlaylistUpDown, false);
    setEncAcceleration(200);
    setIRTolerance(40);
    netserver.requestOnChange(GETCONTROLS, clientId);
    return;
  }
  if (strcmp(val, "1") == 0) {
    config.reset();
    return;
  }
}

void Config::setDefaults() {
  store.config_set = 4262;
  store.version = CONFIG_VERSION;
  store.volume = 12;
  store.balance = 0;
  store.trebble = 0;
  store.middle = 0;
  store.bass = 0;
  store.lastStation = 0;
  store.countStation = 0;
  store.lastSSID = 0;
  store.audioinfo = false;
  store.smartstart = 2;
  store.tzHour = 3;
  store.tzMin = 0;
  store.timezoneOffset = 0;

  store.vumeter=false;
  store.softapdelay=0;
  store.flipscreen=false;
  store.invertdisplay=false;
  store.numplaylist=false;
  store.fliptouch=false;
  store.dbgtouch=false;
  store.dspon=true;
  store.brightness=100;
  store.contrast=55;
  strlcpy(store.sntp1,"ntp1.time.in.ua", 35);
  strlcpy(store.sntp2,"time.google.com", 35);
  store.showweather=false;
  strlcpy(store.weatherlat,"55.7512", 10);
  strlcpy(store.weatherlon,"37.6184", 10);
  strlcpy(store.weatherkey,"", WEATHERKEY_LENGTH);
  //store.btSourceEnabled = 0;
  store.lastSdStation = 0;
  store.lastSdPlaylist = 0;
  store.sdsnuffle = false;
  store.volsteps = 1;
  store.encacc = 200;
  store.play_mode = 0;
  store.irtlp = 35;
  store.btnpullup = true;
  store.btnlongpress = 200;
  store.btnclickticks = 300;
  store.btnpressticks = 500;
  store.encpullup = false;
  store.enchalf = false;
  store.enc2pullup = false;
  store.enc2half = false;
  store.forcemono = false;
  store.i2sinternal = false;
  store.rotate90 = false;
  store.screensaverEnabled = false;
  store.screensaverTimeout = 20;
  store.screensaverBlank = 0;
  snprintf(store.mdnsname, MDNS_LENGTH, "yoradio-%x", (unsigned int)getChipId());
  store.skipPlaylistUpDown = false;
  store.screensaverPlayingEnabled = false;
  store.screensaverPlayingTimeout = 20;
  store.screensaverPlayingBlank = false;
  store.screensaverPlayingVu = false;
  store.screensaverPlaying6E5C = false;
  store.screensaver6E5CStyle = 0;
  store.screensaver6E5CCycleMin = 5;
  store.vuAgcPreset = 2;
  store.vuSensitivity = 100;
  store.usbHostMode = false;


  
  store.abuff = VS1053_CS==255?7:10;
  store.telnet = true;
  store.watchdog = true;
  store.timeSyncInterval = 60;
  store.timeSyncIntervalRTC = 24;
  store.weatherSyncInterval = 30;
  strlcpy(store.autoStartTime, "", sizeof(store.autoStartTime));
  strlcpy(store.autoStopTime, "", sizeof(store.autoStopTime));

  store.vufadespeed = 8;
  store.screensaverVufadespeed = 8;
  #ifdef GRND_HEIGHT
    store.grndlevel = GRND_HEIGHT;
  #else
    store.grndlevel = 0;
  #endif

  #ifdef BATTERY_ON
    store.batteryon = true;
  #else
    store.batteryon = false;
  #endif
  #ifdef HIDE_VOLT
    store.voltageon = false;
  #else
    store.voltageon = true;
  #endif
  #ifdef DELTA_BAT
    store.batoffset = DELTA_BAT;
  #else
    store.batoffset = 0.0f;
  #endif

  #if (BRIGHTNESS_PIN!=255)
    #ifdef DOWN_LEVEL
      store.faderon = true;
      store.fadermin = DOWN_LEVEL;
    #else
      store.fadermin = 2;
    #endif
    #ifdef DOWN_INTERVAL
      store.faderon = true;
      store.fadertimeout = DOWN_INTERVAL;
    #else
      store.fadertimeout = 60;
    #endif
  #else
    store.faderon = false;
    store.fadermin = 0;
    store.fadertimeout = 0;
  #endif

  store.autoTimerEnabled   = false;
  store.autoTimerStation   = 0;
  store.autoTimerVolume    = 12;
  store.autoTimerLastStart = 0;
  store.autoTimerLastStop  = 0;
  store.autoTimerDays      = 0x7F;
  store.autoTimerStopAlways = true;
  store.autoTimerFadeOutSec = 10;
  store.autoTimerSource     = 0;

  store.muteBtDelay = MUTE_BT_DELAY;
#if IR_PIN!=255
  for (uint8_t i = 0; i < 18; i++) store.irActions[i] = i;
  store.irActionsExtra[0] = IR_SD_PLAYLISTS;
  store.irActionsExtra[1] = IR_SD_PREV;
  store.irActionsExtra[2] = IR_SD_NEXT;
  store.irActionsExtra[3] = IR_SEEK_BACK;
  store.irActionsExtra[4] = IR_SEEK_FORWARD;
  store.irActionsExtra[5] = IR_POWER;
    memset(store.irValuesExtra, 0, sizeof(store.irValuesExtra));
  store.irActionPause = IR_PAUSE;
  store.irActionBtSource = IR_BT_SOURCE;
#endif


  // --- ВАЖНО: фиксируем дефолты в EEPROM ---
  EEPROM.put(EEPROM_START, store);
  EEPROM.commit();
}

void Config::setTimezone(int8_t tzh, int8_t tzm) {
  saveValue(&store.tzHour, tzh, false);
  saveValue(&store.tzMin, tzm);
}

void Config::setTimezoneOffset(uint16_t tzo) {
  saveValue(&store.timezoneOffset, tzo);
}

uint16_t Config::getTimezoneOffset() {
  return 0;
}

void Config::setSnuffle(bool sn){
  saveValue(&store.sdsnuffle, sn);
  if(store.sdsnuffle) player.next();
}

#if IR_PIN!=255
void Config::saveIR(){
  eepromWrite(EEPROM_START_IR, ircodes);
  EEPROM.put(EEPROM_START, store);
  EEPROM.commit();
}
#endif

void Config::saveVolume(){
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  if (bluetoothActive) {
    store.btSinkVolume = store.volume;
    if (s_savedRadioVolume != 255) {
      uint8_t activeVol = store.volume;
      store.volume = s_savedRadioVolume;
      saveConfig();
      store.volume = activeVol;
    } else {
      saveConfig();
    }
    return;
  }
  if (s_btSpeakerVolumeActive) {
    store.btSpkVolume = store.volume;
    if (s_savedRadioVolume != 255) {
      uint8_t activeVol = store.volume;
      store.volume = s_savedRadioVolume;
      saveConfig();
      store.volume = activeVol;
    } else {
      saveConfig();
    }
    return;
  }
#endif
  saveValue(&store.volume, store.volume, true, true);
}


uint8_t Config::setVolume(uint8_t val) {
  store.volume = val;
  display.putRequest(DRAWVOL);
  netserver.requestOnChange(VOLUME, 0);
  return store.volume;
}

void Config::setTone(int8_t bass, int8_t middle, int8_t trebble) {
  saveValue(&store.bass, bass, false);
  saveValue(&store.middle, middle, false);
  saveValue(&store.trebble, trebble);
  player.setTone(store.bass, store.middle, store.trebble);
  netserver.requestOnChange(EQUALIZER, 0);
}

void Config::setSmartStart(uint8_t ss) {
  saveValue(&store.smartstart, ss);
}

void Config::setVuFadespeed(uint8_t vufs) {
    saveValue(&store.vufadespeed, vufs);
}

void Config::setScreensaverVuFadespeed(uint8_t vufs) {
    saveValue(&store.screensaverVufadespeed, vufs);
}

void Config::setGRNDLevel(uint16_t grndl) {
    saveValue(&store.grndlevel, grndl, true);
}

void Config::setBalance(int8_t balance) {
  saveValue(&store.balance, balance);
  player.setBalance(store.balance);
  netserver.requestOnChange(BALANCE, 0);
}

uint8_t Config::setLastStation(uint16_t val) {
  lastStation(val);
  return lastStation();
}

uint8_t Config::setCountStation(uint16_t val) {
  saveValue(&store.countStation, val);
  return store.countStation;
}

uint8_t Config::setLastSSID(uint8_t val) {
  saveValue(&store.lastSSID, val);
  return store.lastSSID;
}

void Config::setTitle(const char* title) {
  vuThreshold = 0;
  memset(config.station.title, 0, BUFLEN);
  strlcpy(config.station.title, title, BUFLEN);
  u8fix(config.station.title);
  netserver.requestOnChange(TITLE, 0);
  netserver.loop();
  display.putRequest(NEWTITLE);
}

void Config::setStation(const char* station) {
  memset(config.station.name, 0, BUFLEN);
  strlcpy(config.station.name, station, BUFLEN);
  u8fix(config.station.title);
}

void Config::indexPlaylist() {
  File playlist = SPIFFS.open(PLAYLIST_PATH, "r");
  if (!playlist) {
    return;
  }
  int sOvol;
  File index = SPIFFS.open(INDEX_PATH, "w");
  while (playlist.available()) {
    uint32_t pos = playlist.position();
    if (parseCSV(playlist.readStringUntil('\n').c_str(), tmpBuf, tmpBuf2, sOvol)) {
      index.write((uint8_t *) &pos, 4);
    }
  }
  index.close();
  playlist.close();
}

void Config::initPlaylist() {
  if (!SPIFFS.exists(INDEX_PATH)) indexPlaylist();
}

const char* Config::realPlaylistPath() {
  if (getMode() == PM_WEB) return PLAYLIST_PATH;
  if (sdPlaylistSelectMode) return SD_PLAYLISTS_LIST;
  snprintf(_realPlaylistPath, sizeof(_realPlaylistPath),
           SD_PLAYLISTS_DIR "/pl_%u.csv", store.lastSdPlaylist);
  return _realPlaylistPath;
}

// БЫЛО:
const char* Config::realIndexPath() {
  if (getMode() == PM_WEB) return INDEX_PATH;
  if (sdPlaylistSelectMode) return SD_PLAYLISTS_INDEX;
  snprintf(_realIndexPath, sizeof(_realIndexPath),
           SD_PLAYLISTS_DIR "/pl_%u.idx", store.lastSdPlaylist);
  return _realIndexPath;
}

uint16_t Config::sdPlaylistCount() {
#if defined(USE_SD) || defined(USE_USB_HOST)
  return sdman.playlistCount();
#else
  return 0;
#endif
}

bool Config::setSdPlaylist(uint8_t playlist) {
#if defined(USE_SD) || defined(USE_USB_HOST)
  if (getMode() != PM_SDCARD || playlist >= sdPlaylistCount()) return false;
  saveValue(&store.lastSdPlaylist, playlist);
  saveValue(&store.lastSdStation, (uint16_t)1);
  sdResumePos = 0;
  sdPlaylistSelectMode = false;
  if (playlistLength() > 0) loadStation(1);
  return true;
#else
  (void)playlist;
  return false;
#endif
}

const char* Config::sdPlaylistTrackPath() {

  snprintf(_realPlaylistPath, sizeof(_realPlaylistPath),
           SD_PLAYLISTS_DIR "/pl_%u.csv", store.lastSdPlaylist);
  return _realPlaylistPath;
}

uint16_t Config::playlistLength(){
  uint16_t out = 0;
  if (SDPLFS()->exists(realIndexPath())) {
    File index = SDPLFS()->open(realIndexPath(), "r");
    if (index) {
      out = index.size() / sizeof(uint32_t);
      index.close();
    }
  }
  return out;
}
bool Config::loadStation(uint16_t ls) {
  int sOvol;
  uint16_t cs = playlistLength();
  if (cs == 0) {
    memset(station.url, 0, BUFLEN);
    memset(station.name, 0, BUFLEN);
    strncpy(station.name, "ёRadio", BUFLEN);
    station.ovol = 0;
    return false;
  }
  if (ls == 0 || ls > cs) {
    ls = 1;
  }
  File playlist = SDPLFS()->open(realPlaylistPath(), "r");
  File index = SDPLFS()->open(realIndexPath(), "r");
  if (!playlist || !index) {
    if (playlist) playlist.close();
    if (index) index.close();
    return false;
  }
  uint32_t pos = 0;
  if (!index.seek((ls - 1) * sizeof(uint32_t), SeekSet) ||
      index.readBytes((char*)&pos, sizeof(pos)) != sizeof(pos) ||
      !playlist.seek(pos, SeekSet)) {
    index.close();
    playlist.close();
    return false;
  }
  index.close();
  const bool loaded = parseCSV(playlist.readStringUntil('\n').c_str(), tmpBuf, tmpBuf2, sOvol);
  if (loaded) {
    memset(station.url, 0, BUFLEN);
    memset(station.name, 0, BUFLEN);
    strncpy(station.name, tmpBuf, BUFLEN);
    strncpy(station.url, tmpBuf2, BUFLEN);
    station.ovol = sOvol;
    setLastStation(ls);
  }
  playlist.close();
  return loaded;
}

char * Config::stationByNum(uint16_t num){
  if (num == 0 || num > playlistLength()) {
    _stationBuf[0] = '\0';
    return _stationBuf;
  }
  File playlist = SDPLFS()->open(realPlaylistPath(), "r");
  File index = SDPLFS()->open(realIndexPath(), "r");
  if (!playlist || !index) {
    if (playlist) playlist.close();
    if (index) index.close();
    _stationBuf[0] = '\0';
    return _stationBuf;
  }
  uint32_t pos = 0;
  memset(_stationBuf, 0, sizeof(_stationBuf));
  if (!index.seek((num - 1) * sizeof(uint32_t), SeekSet) ||
      index.readBytes((char*)&pos, sizeof(pos)) != sizeof(pos) ||
      !playlist.seek(pos, SeekSet)) {
    index.close();
    playlist.close();
    return _stationBuf;
  }
  index.close();
  strncpy(_stationBuf, playlist.readStringUntil('\t').c_str(), sizeof(_stationBuf));
  playlist.close();
  return _stationBuf;
}

void Config::escapeQuotes(const char* input, char* output, size_t maxLen) {
  size_t j = 0;
  for (size_t i = 0; input[i] != '\0' && j < maxLen - 1; ++i) {
    if (input[i] == '"' && j < maxLen - 2) {
      output[j++] = '\\';
      output[j++] = '"';
    } else {
      output[j++] = input[i];
    }
  }
  output[j] = '\0';
}

bool Config::parseCSV(const char* line, char* name, char* url, int &ovol) {
  char *tmpe;
  const char* cursor = line;
  char buf[5];
  tmpe = strstr(cursor, "\t");
  if (tmpe == NULL) return false;
  strlcpy(name, cursor, tmpe - cursor + 1);
  if (strlen(name) == 0) return false;
  cursor = tmpe + 1;
  tmpe = strstr(cursor, "\t");
  if (tmpe == NULL) return false;
  strlcpy(url, cursor, tmpe - cursor + 1);
  if (strlen(url) == 0) return false;
  cursor = tmpe + 1;
  if (strlen(cursor) == 0) return false;
  strlcpy(buf, cursor, 4);
  ovol = atoi(buf);
  return true;
}

bool Config::parseJSON(const char* line, char* name, char* url, int &ovol) {
  char* tmps, *tmpe;
  const char* cursor = line;
  char port[8], host[246], file[254];
  tmps = strstr(cursor, "\":\"");
  if (tmps == NULL) return false;
  tmpe = strstr(tmps, "\",\"");
  if (tmpe == NULL) return false;
  strlcpy(name, tmps + 3, tmpe - tmps - 3 + 1);
  if (strlen(name) == 0) return false;
  cursor = tmpe + 3;
  tmps = strstr(cursor, "\":\"");
  if (tmps == NULL) return false;
  tmpe = strstr(tmps, "\",\"");
  if (tmpe == NULL) return false;
  strlcpy(host, tmps + 3, tmpe - tmps - 3 + 1);
  if (strlen(host) == 0) return false;
  if (strstr(host, "http://") == NULL && strstr(host, "https://") == NULL) {
    sprintf(file, "http://%s", host);
    strlcpy(host, file, strlen(file) + 1);
  }
  cursor = tmpe + 3;
  tmps = strstr(cursor, "\":\"");
  if (tmps == NULL) return false;
  tmpe = strstr(tmps, "\",\"");
  if (tmpe == NULL) return false;
  strlcpy(file, tmps + 3, tmpe - tmps - 3 + 1);
  cursor = tmpe + 3;
  tmps = strstr(cursor, "\":\"");
  if (tmps == NULL) return false;
  tmpe = strstr(tmps, "\",\"");
  if (tmpe == NULL) return false;
  strlcpy(port, tmps + 3, tmpe - tmps - 3 + 1);
  int p = atoi(port);
  if (p > 0) {
    sprintf(url, "%s:%d%s", host, p, file);
  } else {
    sprintf(url, "%s%s", host, file);
  }
  cursor = tmpe + 3;
  tmps = strstr(cursor, "\":\"");
  if (tmps == NULL) return false;
  tmpe = strstr(tmps, "\"}");
  if (tmpe == NULL) return false;
  strlcpy(port, tmps + 3, tmpe - tmps - 3 + 1);
  ovol = atoi(port);
  return true;
}

bool Config::parseWsCommand(const char* line, char* cmd, char* val, uint8_t cSize) {
  char *tmpe;
  tmpe = strstr(line, "=");
  if (tmpe == NULL) return false;
  memset(cmd, 0, cSize);
  strlcpy(cmd, line, tmpe - line + 1);
  memset(val, 0, cSize);
  strlcpy(val, tmpe + 1, strlen(line) - strlen(cmd) + 1);
  return true;
}

bool Config::parseSsid(const char* line, char* ssid, char* pass) {
  char *tmpe;
  tmpe = strstr(line, "\t");
  if (tmpe == NULL) return false;
  uint16_t pos = tmpe - line;
  if (pos > 29 || strlen(line) > 71) return false;
  memset(ssid, 0, 30);
  strlcpy(ssid, line, pos + 1);
  memset(pass, 0, 40);
  strlcpy(pass, line + pos + 1, strlen(line) - pos);
  return true;
}

bool Config::saveWifiFromNextion(const char* post){
  File file = SPIFFS.open(SSIDS_PATH, "w");
  if (!file) {
    return false;
  } else {
    file.print(post);
    file.close();
    ESP.restart();
    return true;
  }
}

bool Config::saveWifi() {
  if (!SPIFFS.exists(TMP_PATH)) return false;
  SPIFFS.remove(SSIDS_PATH);
  SPIFFS.rename(TMP_PATH, SSIDS_PATH);
  ESP.restart();
  return true;
}

void Config::setTimeConf(){
  if(strlen(store.sntp1)>0 && strlen(store.sntp2)>0){
    configTime(store.tzHour * 3600 + store.tzMin * 60, getTimezoneOffset(), store.sntp1, store.sntp2);
  }else if(strlen(store.sntp1)>0){
    configTime(store.tzHour * 3600 + store.tzMin * 60, getTimezoneOffset(), store.sntp1);
  }
}

bool Config::initNetwork() {
  File file = SPIFFS.open(SSIDS_PATH, "r");
  if (!file || file.isDirectory()) {
    return false;
  }
  char ssidval[30], passval[40];
  uint8_t c = 0;
  while (file.available()) {
    if (parseSsid(file.readStringUntil('\n').c_str(), ssidval, passval)) {
      strlcpy(ssids[c].ssid, ssidval, 30);
      strlcpy(ssids[c].password, passval, 40);
      ssidsCount++;
      c++;
    }
  }
  file.close();
  return true;
}

void Config::setBrightness(bool dosave){
#if BRIGHTNESS_PIN!=255
  if(!store.dspon && dosave) {
    display.wakeup();
  }
  analogWrite(BRIGHTNESS_PIN, map(store.brightness, 0, 100, 0, 255));
  if(!store.dspon) store.dspon = true;
  if(dosave){
    saveValue(&store.brightness, store.brightness, false, true);
    saveValue(&store.dspon, store.dspon, true, true);
  }
#endif
#ifdef USE_NEXTION
  nextion.wake();
  char cmd[15];
  snprintf(cmd, 15, "dims=%d", store.brightness);
  nextion.putcmd(cmd);
  if(!store.dspon) store.dspon = true;
  if(dosave){
    saveValue(&store.brightness, store.brightness, false, true);
    saveValue(&store.dspon, store.dspon, true, true);
  }
#endif
}

void Config::setDspOn(bool dspon, bool saveval){
  if(saveval){
    store.dspon = dspon;
    saveValue(&store.dspon, store.dspon, true, true);
  }
#ifdef USE_NEXTION
  if(!dspon) nextion.sleep();
  else nextion.wake();
#endif
  if(!dspon){
#if BRIGHTNESS_PIN!=255
  analogWrite(BRIGHTNESS_PIN, 0);
#endif
    display.deepsleep();
  }else{
    display.wakeup();
#if BRIGHTNESS_PIN!=255
  analogWrite(BRIGHTNESS_PIN, map(store.brightness, 0, 100, 0, 255));
#endif
  }
}

void Config::doSleep(){
  if(BRIGHTNESS_PIN!=255) analogWrite(BRIGHTNESS_PIN, 0);
  display.deepsleep();
#ifdef USE_NEXTION
  nextion.sleep();
#endif
#if !defined(ARDUINO_ESP32C3_DEV)
  if(WAKE_PIN!=255) esp_sleep_enable_ext0_wakeup((gpio_num_t)WAKE_PIN, LOW);
  esp_sleep_enable_timer_wakeup(config.sleepfor * 60 * 1000000ULL);
  esp_deep_sleep_start();
#endif
}

void Config::doSleepW(){
  if(BRIGHTNESS_PIN!=255) analogWrite(BRIGHTNESS_PIN, 0);
  display.deepsleep();
#ifdef USE_NEXTION
  nextion.sleep();
#endif
#if !defined(ARDUINO_ESP32C3_DEV)
  if(WAKE_PIN!=255) esp_sleep_enable_ext0_wakeup((gpio_num_t)WAKE_PIN, LOW);
  esp_deep_sleep_start();
#endif
}

void Config::sleepForAfter(uint16_t sf, uint16_t sa){
  sleepfor = sf;
  if(sa > 0) timekeeper.waitAndDo(sa * 60, doSleep);
  else doSleep();
}

void Config::bootInfo() {
  BOOTLOG("************************************************");
  BOOTLOG("*           ёPadio v%s          *", YOVERSION);
  BOOTLOG("************************************************");
  BOOTLOG("------------------------------------------------");
  BOOTLOG("arduino:\t%d", ARDUINO);
  BOOTLOG("compiler:\t%s", __VERSION__);
  BOOTLOG("esp32core:\t%d.%d.%d", ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH);
  uint32_t chipId = 0;
  for(int i=0; i<17; i=i+8) {
    chipId |= ((ESP.getEfuseMac() >> (40 - i)) & 0xff) << i;
  }
  BOOTLOG("chip:\t\tmodel: %s | rev: %d | id: %lu | cores: %d | psram: %lu", ESP.getChipModel(), ESP.getChipRevision(), chipId, ESP.getChipCores(), ESP.getPsramSize());
    #ifdef ARDUINO_ESP32S3_DEV
      BOOTLOG("display:\tmodel: %d, (CS-%d, DC-%d, RST-%d, SPI-%s)", DSP_MODEL, TFT_CS, TFT_DC, TFT_RST,  "FSPI, MOSI-11, SCLK-12");
    #else
      BOOTLOG("display:\tmodel: %d, (CS-%d, DC-%d, RST-%d, SPI-%s)", DSP_MODEL, TFT_CS, TFT_DC, TFT_RST, DSP_HSPI?"HSPI":"VSPI, MOSI-11, SCLK-12");
    #endif
  if(VS1053_CS==255) {
    BOOTLOG("audio:\t\t%s (DOUT-%d, BCLK-%d, LRC-%d)\tVersion %s", "I2S", I2S_DOUT, I2S_BCLK, I2S_LRC, I2SVER);
  }else{
    #ifdef ARDUINO_ESP32S3_DEV
        BOOTLOG("audio:\t\t%s (CS-%d, DCS-%d, DREQ-%d, RST-%d, SPI-%s)  Version %s", "VS1053", VS1053_CS, VS1053_DCS, VS1053_DREQ, VS1053_RST, "FSPI", I2SVER);
    #else
        BOOTLOG("audio:\t\t%s (CS-%d, DCS-%d, DREQ-%d, RST-%d, SPI-%s)  Version %s", "VS1053", VS1053_CS, VS1053_DCS, VS1053_DREQ, VS1053_RST, VS_HSPI?"HSPI":"VSPI", I2SVER);
    #endif
  }
  BOOTLOG("audioinfo:\t%s", store.audioinfo?"true":"false");
  BOOTLOG("smartstart:\t%d", store.smartstart);
  BOOTLOG("vumeter:\t%s", store.vumeter?"true":"false");
  BOOTLOG("softapdelay:\t%d", store.softapdelay);
  BOOTLOG("flipscreen:\t%s", store.flipscreen?"true":"false");
  BOOTLOG("invertdisplay:\t%s", store.invertdisplay?"true":"false");
  BOOTLOG("showweather:\t%s", store.showweather?"true":"false");
  BOOTLOG("buttons:\tleft=%d, center=%d, right=%d, up=%d, down=%d, mode=%d, pullup=%s", BTN_LEFT, BTN_CENTER, BTN_RIGHT, BTN_UP, BTN_DOWN, BTN_MODE, BTN_INTERNALPULLUP?"ON":"OFF");
  BOOTLOG("encoders:\tl1=%d, b1=%d, r1=%d, pullup=%s, l2=%d, b2=%d, r2=%d, pullup=%s", ENC_BTNL, ENC_BTNB, ENC_BTNR, ENC_INTERNALPULLUP?"ON":"OFF", ENC2_BTNL, ENC2_BTNB, ENC2_BTNR, ENC2_INTERNALPULLUP?"ON":"OFF");
  if(IR_PIN!=255) {BOOTLOG("ir:\t\t%d", IR_PIN);}else{BOOTLOG("ir:\t\tNONE");}
  if(SDC_CS!=255) {BOOTLOG("SD:\t\tCS-%d", SDC_CS);}else{BOOTLOG("SD:\t\tNONE");}
  BOOTLOG("battery:\t%s", (config.store.batteryon)?"ON":"OFF");
  BOOTLOG("------------------------------------------------");
}