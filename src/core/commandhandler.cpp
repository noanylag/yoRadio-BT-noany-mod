#include <Arduino.h>
#include "options.h"
#include "commandhandler.h"
#include "player.h"
#include "display.h"
#include "netserver.h"
#include "config.h"
#include "controls.h"
#include "telnet.h"
#include "sdmanager.h"
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
#include "../bt/bt_bridge.h"
#endif


#if DSP_MODEL==DSP_DUMMY
#define DUMMYDISPLAY
#endif

CommandHandler cmd;

bool CommandHandler::exec(const char *command, const char *value, uint8_t cid) {
  if (strEquals(command, "start"))    { if(!config.bluetoothActive) player.sendCommand({PR_PLAY, config.lastStation()}); return true; }
  if (strEquals(command, "stop"))     { if(!config.bluetoothActive) player.sendCommand({PR_STOP, 0}); return true; }
   if (strEquals(command, "toggle")) {
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
    if (config.bluetoothActive) {
      bool playing = (btBridge.state().status.play == JBT_PLAY_PLAYING);
      btBridge.sendKey(playing ? JBT_KEY_PAUSE : JBT_KEY_PLAY);
      return true;
    }
#endif
    player.toggle();
    return true;
  }

    if (strEquals(command, "bluetooth")){ config.toggleBluetooth(); return true; }
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
            if (strEquals(command, "btsource")) {
    bool on = atoi(value) != 0;
    config.saveValue(&config.store.btSourceEnabled, (uint16_t)(on ? 1 : 0));
    if (on && config.bluetoothActive) config.toggleBluetooth();

    btBridge.setMode(on ? JBT_MODE_SOURCE : JBT_MODE_OFF);
    if (on) {
      delay(50);
      uint32_t sr = player.getSampleRate();
      if (sr < 8000 || sr > 96000) sr = 44100;
      btBridge.sendI2SFormat(sr, 32, 2);
      
    } else {
      player.setVol(config.store.volume);
    }
    return true;
  }




  if (strEquals(command, "btscan"))    { btBridge.scan(atoi(value) != 0); return true; }
  if (strEquals(command, "btconnect")) { btBridge.connect(value); return true; }
  if (strEquals(command, "btdisc"))    { btBridge.disconnect(); return true; }
#endif

  if (strEquals(command, "prev")) {
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
    if (config.bluetoothActive) { btBridge.sendKey(JBT_KEY_PREV); return true; }
#endif
    player.prev();
    return true;
  }
  if (strEquals(command, "next")) {
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
    if (config.bluetoothActive) { btBridge.sendKey(JBT_KEY_NEXT); return true; }
#endif
    player.next();
    return true;
  }
  if (strEquals(command, "volm"))     { player.stepVol(false); return true; }
  if (strEquals(command, "volp"))     { player.stepVol(true); return true; }
#if defined(USE_SD) || defined(USE_USB_HOST)
  if (strEquals(command, "mode"))     { config.changeMode(atoi(value)); return true; }
#endif
  if (strEquals(command, "reset") && cid==0)    { config.reset(); return true; }
  if (strEquals(command, "ballance")) { config.setBalance(atoi(value)); return true; }
  if (strEquals(command, "playstation") || strEquals(command, "play")){ 
    int id = atoi(value);
    if (id < 1) id = 1;
    uint16_t cs = config.playlistLength();
    if (id > cs) id = cs;
    if(!config.bluetoothActive) player.sendCommand({PR_PLAY, id});
    return true;
  }
  if (strEquals(command, "vol")){
    int v = atoi(value);
    config.store.volume = v < 0 ? 0 : (v > 254 ? 254 : v);
    player.setVol(v);
    return true;
  }
  if (strEquals(command, "dspon"))     { config.setDspOn(atoi(value)!=0); return true; }
  if (strEquals(command, "dim"))       { int d=atoi(value); config.store.brightness = (uint8_t)(d < 0 ? 0 : (d > 100 ? 100 : d)); config.setBrightness(true); return true; }
  if (strEquals(command, "clearspiffs")){ config.spiffsCleanup(); config.saveValue(&config.store.play_mode, static_cast<uint8_t>(PM_WEB)); return true; }
  /*********************************************/
  /****************** WEBSOCKET ****************/
  /*********************************************/
  if (strEquals(command, "getindex"))  { netserver.requestOnChange(GETINDEX, cid); return true; }
  
  if (strEquals(command, "getsystem"))  { netserver.requestOnChange(GETSYSTEM, cid); return true; }
  if (strEquals(command, "getscreen"))  { netserver.requestOnChange(GETSCREEN, cid); return true; }
  if (strEquals(command, "gettimezone")){ netserver.requestOnChange(GETTIMEZONE, cid); return true; }
  if (strEquals(command, "getcontrols")){ netserver.requestOnChange(GETCONTROLS, cid); return true; }
  if (strEquals(command, "getweather")) { netserver.requestOnChange(GETWEATHER, cid); return true; }
  if (strEquals(command, "getactive"))  { netserver.requestOnChange(GETACTIVE, cid); return true; }
  if (strEquals(command, "newmode"))    { config.newConfigMode = atoi(value); netserver.requestOnChange(CHANGEMODE, cid); return true; }
  
  if (strEquals(command, "invertdisplay")){ config.saveValue(&config.store.invertdisplay, static_cast<bool>(atoi(value))); display.invert(); return true; }
  if (strEquals(command, "numplaylist"))  { config.saveValue(&config.store.numplaylist, static_cast<bool>(atoi(value))); display.putRequest(NEWMODE, CLEAR); display.putRequest(NEWMODE, PLAYER); return true; }
  if (strEquals(command, "fliptouch"))    { config.saveValue(&config.store.fliptouch, static_cast<bool>(atoi(value))); flipTS(); return true; }
  if (strEquals(command, "dbgtouch"))     { config.saveValue(&config.store.dbgtouch, static_cast<bool>(atoi(value))); return true; }
  if (strEquals(command, "flipscreen"))   { config.saveValue(&config.store.flipscreen, static_cast<bool>(atoi(value))); display.flip(); display.putRequest(NEWMODE, CLEAR); display.putRequest(NEWMODE, PLAYER); return true; }
  if (strEquals(command, "brightness"))   { if (!config.store.dspon) netserver.requestOnChange(DSPON, 0); config.store.brightness = static_cast<uint8_t>(atoi(value)); config.setBrightness(true); return true; }
  if (strEquals(command, "screenon"))     { config.setDspOn(static_cast<bool>(atoi(value))); return true; }
  if (strEquals(command, "contrast"))     { config.saveValue(&config.store.contrast, static_cast<uint8_t>(atoi(value))); display.setContrast(); return true; }
  if (strEquals(command, "screensaverenabled")){ config.enableScreensaver(static_cast<bool>(atoi(value))); return true; }
  if (strEquals(command, "screensavertimeout")){ config.setScreensaverTimeout(static_cast<uint16_t>(atoi(value))); return true; }
  if (strEquals(command, "screensaverblank"))  { config.setScreensaverBlank(static_cast<uint8_t>(atoi(value))); return true; }
  if (strEquals(command, "screensaverstoptype")){ config.setScreensaverStopType(static_cast<uint8_t>(atoi(value))); return true; }

  if (strEquals(command, "screensaverplayingtimeout")){ config.setScreensaverPlayingTimeout(static_cast<uint16_t>(atoi(value))); return true; }
  if (strEquals(command, "screensaverplayingblank"))  { config.setScreensaverPlayingBlank(static_cast<bool>(atoi(value))); return true; }
  if (strEquals(command, "screensaverplayingvu"))     { config.setScreensaverPlayingVu(static_cast<bool>(atoi(value))); return true; }
  if (strEquals(command, "screensaverplaying6e5c"))   { config.setScreensaverPlaying6E5C(static_cast<bool>(atoi(value))); return true; }
  if (strEquals(command, "abuff")){ config.saveValue(&config.store.abuff, static_cast<uint16_t>(atoi(value))); return true; }
  if (strEquals(command, "telnet")){ config.saveValue(&config.store.telnet, static_cast<bool>(atoi(value))); telnet.toggle(); return true; }
  if (strEquals(command, "watchdog")){ config.saveValue(&config.store.watchdog, static_cast<bool>(atoi(value))); return true; }
  
  if (strEquals(command, "tzh"))        { config.saveValue(&config.store.tzHour, static_cast<int8_t>(atoi(value))); return true; }
  if (strEquals(command, "tzm"))        { config.saveValue(&config.store.tzMin, static_cast<int8_t>(atoi(value))); return true; }
  if (strEquals(command, "sntp2"))      { config.saveValue(config.store.sntp2, value, 35, false); return true; }
  if (strEquals(command, "sntp1"))      { config.setSntpOne(value); return true; }
  if (strEquals(command, "timeint"))    { config.saveValue(&config.store.timeSyncInterval, static_cast<uint16_t>(atoi(value))); return true; }
  if (strEquals(command, "timeintrtc")) { config.saveValue(&config.store.timeSyncIntervalRTC, static_cast<uint16_t>(atoi(value))); return true; }
  
  if (strEquals(command, "volsteps"))         { config.saveValue(&config.store.volsteps, static_cast<uint8_t>(atoi(value))); return true; }
  if (strEquals(command, "encacc"))  { setEncAcceleration(static_cast<uint16_t>(atoi(value))); return true; }
  if (strEquals(command, "irtlp"))            { setIRTolerance(static_cast<uint8_t>(atoi(value))); return true; }
  if (strEquals(command, "oneclickswitching")){ config.saveValue(&config.store.skipPlaylistUpDown, static_cast<bool>(atoi(value))); return true; }
  if (strEquals(command, "showweather"))      { config.setShowweather(static_cast<bool>(atoi(value))); return true; }
  if (strEquals(command, "lat"))              { config.saveValue(config.store.weatherlat, value, 10, false); return true; }
  if (strEquals(command, "lon"))              { config.saveValue(config.store.weatherlon, value, 10, false); return true; }
  if (strEquals(command, "grndl"))    { config.setGRNDLevel(static_cast<uint16_t>(atoi(value))); return true; }	// **********************************
  if (strEquals(command, "key"))              { config.setWeatherKey(value); return true; }
  if (strEquals(command, "wint"))  { config.saveValue(&config.store.weatherSyncInterval, static_cast<uint16_t>(atoi(value))); return true; }
  
  if (strEquals(command, "volume"))  { player.setVol(static_cast<uint8_t>(atoi(value))); return true; }
  if (strEquals(command, "sdpos"))   { config.setSDpos(static_cast<uint32_t>(atoi(value))); return true; }
  if (strEquals(command, "sdseekback")) { player.seekSDBy(-SD_SEEK_STEP_SECONDS); return true; }
  if (strEquals(command, "sdseekforward")) { player.seekSDBy(SD_SEEK_STEP_SECONDS); return true; }
  if (strEquals(command, "snuffle")) { config.setSnuffle(strcmp(value, "true") == 0); return true; }
  if (strEquals(command, "balance")) { config.setBalance(static_cast<uint8_t>(atoi(value))); return true; }
  if (strEquals(command, "reboot"))  { ESP.restart(); return true; }
  if (strEquals(command, "boot"))    { ESP.restart(); return true; }
  if (strEquals(command, "format"))  { SPIFFS.format(); ESP.restart(); return true; }
  if (strEquals(command, "submitplaylist"))  { player.sendCommand({PR_STOP, 0}); return true; }

#if IR_PIN!=255
  if (strEquals(command, "irbtn"))  {
    int button = atoi(value);
    if (button == -1 || (button >= 0 && button < IR_BUTTON_COUNT)) config.setIrBtn(button);
    return true;
  }
  if (strEquals(command, "chkid"))  {
    int slot = atoi(value);
    if (slot >= 0 && slot < 3) config.irchck = static_cast<uint8_t>(slot);
    return true;
  }
  if (strEquals(command, "irclr"))  {
    int slot = atoi(value);
    if (config.irindex >= 0 && config.irindex < IR_BUTTON_COUNT && slot >= 0 && slot < 3) {
      config.setIrCode(config.irindex, slot, 0);
      netserver.irValsToWs();
    }
    return true;
  }
  if (strEquals(command, "iraction"))  {
    int action = atoi(value);
    if (config.irindex >= 0 && config.irindex < IR_BUTTON_COUNT &&
        ((action >= 0 && action <= IR_PAUSE) || action == IR_NONE)) {
      config.setIrAction(config.irindex, static_cast<uint8_t>(action));
      netserver.irValsToWs();
    }
    return true;
  }
#endif
  if (strEquals(command, "reset"))  { config.resetSystem(value, cid); return true; }

  if (strEquals(command, "smartstart")){ uint8_t ss = atoi(value) == 1 ? 1 : 2; if (!player.isRunning() && ss == 1) ss = 0; config.setSmartStart(ss); return true; }
  if (strEquals(command, "audioinfo")) { config.saveValue(&config.store.audioinfo, static_cast<bool>(atoi(value))); display.putRequest(AUDIOINFO); return true; }
  if (strEquals(command, "vumeter"))   { config.saveValue(&config.store.vumeter, static_cast<bool>(atoi(value))); display.putRequest(SHOWVUMETER); return true; }
  if (strEquals(command, "usbhost"))   {
    const bool enabled = atoi(value) != 0;
    if(enabled != config.store.usbHostMode){
      if(config.getMode() == PM_SDCARD && player.isRunning()) player.sendCommand({PR_STOP, 0});
      if(sdman.ready) sdman.stop();
      config.saveValue(&config.store.usbHostMode, enabled);
      delay(500);
      esp_restart();
    }
    return true;
  }
  if (strEquals(command, "softap"))    { config.saveValue(&config.store.softapdelay, static_cast<uint8_t>(atoi(value))); return true; }
  if (strEquals(command, "mdnsname"))  { config.saveValue(config.store.mdnsname, value, MDNS_LENGTH); return true; }
  if (strEquals(command, "rebootmdns")){
    if(strlen(config.store.mdnsname)>0) snprintf(config.tmpBuf, sizeof(config.tmpBuf), "{\"redirect\": \"http://%s.local/settings.html\"}", config.store.mdnsname);
    else snprintf(config.tmpBuf, sizeof(config.tmpBuf), "{\"redirect\": \"http://%s/settings.html\"}", config.ipToStr(WiFi.localIP()));
    websocket.text(cid, config.tmpBuf); delay(500); ESP.restart();
    return true;
  }
  
  return false;
}
