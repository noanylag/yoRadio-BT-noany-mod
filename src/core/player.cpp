#include "options.h"
#include <time.h>
#include "player.h"


#include "config.h"
#include "telnet.h"
#include "display.h"
#include "sdmanager.h"
#include "netserver.h"
#include "timekeeper.h"
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
#include "../bt/bt_bridge.h"
#endif

#include "../displays/tools/l10n.h"
#include "../pluginsManager/pluginsManager.h"
#ifdef USE_NEXTION
#include "../displays/nextion.h"
#endif
Player player;
QueueHandle_t playerQueue;

#if VS1053_CS!=255 && !I2S_INTERNAL
  #if VS_HSPI
    Player::Player(): Audio(VS1053_CS, VS1053_DCS, VS1053_DREQ, &SPI2) {}
  #else
    Player::Player(): Audio(VS1053_CS, VS1053_DCS, VS1053_DREQ, &SPI) {}
  #endif
  void ResetChip(){
    pinMode(VS1053_RST, OUTPUT);
    digitalWrite(VS1053_RST, LOW);
    delay(30);
    digitalWrite(VS1053_RST, HIGH);
    delay(100);
  }
#else
  #if !I2S_INTERNAL
    Player::Player() {}
  #else
    Player::Player(): Audio(true, I2S_DAC_CHANNEL_BOTH_EN)  {}
  #endif
#endif


void Player::init() {
  Serial.print("##[BOOT]#\tplayer.init\t");
  playerQueue=NULL;
  _resumeFilePos = 0;
  _sdPaused = false;
  _hasError=false;
  _mutePinPending = false;
  _mutePinTarget = false;
  _mutePinStartTick = 0;
  playerQueue = xQueueCreate( 5, sizeof( playerRequestParams_t ) );
  if(MUTE_PIN!=255) pinMode(MUTE_PIN, OUTPUT);
  setOutputPins(false);
  delay(50);
#ifdef MQTT_ROOT_TOPIC
  memset(burl, 0, MQTT_BURL_SIZE);
#endif
  #if I2S_DOUT!=255
    #if !I2S_INTERNAL
      #ifndef I2S_MCLK
        setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
		setOutputSampleRate(SR_44100);

      #else
        setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT, I2S_MCLK);
      #endif
    #endif
  #else
    SPI.begin();
    if(VS1053_RST>0) ResetChip();
    begin();
  #endif
  setBalance(config.store.balance);
  setTone(config.store.bass, config.store.middle, config.store.trebble);
  setVolume(0);
  _status = STOPPED;
  _volTimer=false;

  // === fade-in ===
  _fadeActive = false;
  _fadeCurrent = 0;
  _fadeTarget = 0;
  _fadeLastTick = 0;
  _fadeIntervalMs = 500;
  _fadeOutActive = false;
  _fadeOutStartVolume = 0;
  _fadeOutStartTick = 0;
  _fadeOutLastTick = 0;
  _fadeOutDurationMs = 0;

  //randomSeed(analogRead(0));
  #if PLAYER_FORCE_MONO
    forceMono(true);
  #endif
  _loadVol(config.store.volume);
  setConnectionTimeout(CONNECTION_TIMEOUT, CONNECTION_TIMEOUT_SSL);
  Serial.println("done");
}

void Player::sendCommand(playerRequestParams_t request){
  if(playerQueue==NULL) return;
  xQueueSend(playerQueue, &request, PLQ_SEND_DELAY);
}

void Player::resetQueue(){
  if(playerQueue!=NULL) xQueueReset(playerQueue);
}

void Player::stopInfo() {
  if (config.store.smartstart < 2) config.setSmartStart(0);			// ************************
  netserver.requestOnChange(MODE, 0);
}

void Player::setError(){
  _hasError=true;
  _status = ERROR;							//**************************************
  config.setTitle(config.tmpBuf);
  telnet.printf("##ERROR#:\t%s\n", config.tmpBuf);
}

void Player::setError(const char *e){
  strlcpy(config.tmpBuf, e, sizeof(config.tmpBuf));
  setError();
}

void Player::_stop(bool alreadyStopped, bool bluetoothTransition){
  log_i("%s called", __func__);
  const bool wasPlaying = _status == PLAYING;
  if (_sdPaused) Audio::pauseResume();
  _sdPaused = false;
  cancelFadeIn();
  _fadeOutActive = false;
  config.sdResumePos = 0;

  _status = STOPPED;
  setOutputPins(false, bluetoothTransition);

  _status = STOPPED;
  setOutputPins(false, bluetoothTransition);
  if(!_hasError) config.setTitle((display.mode()==LOST || display.mode()==UPDATING || bluetoothTransition || config.bluetoothActive)?"":LANG::const_PlStopped);
  config.station.bitrate = 0;
  config.setBitrateFormat(BF_UNKNOWN);
  #ifdef USE_NEXTION
    nextion.bitrate(config.station.bitrate);
  #endif
  setDefaults();
  if(!alreadyStopped) stopSong();
  netserver.requestOnChange(BITRATE, 0);
  display.putRequest(DBITRATE);
  display.putRequest(PSTOP);
  if (!alreadyStopped && wasPlaying && (display.mode() == SCREENSAVER || display.mode() == SCREENBLANK)) {
    display.putRequest(NEWMODE, PLAYER);
  }


  if(!lockOutput) stopInfo();
  if (player_on_stop_play) player_on_stop_play();
  pm.on_stop_play();
}

void Player::initHeaders(const char *file) {
  if(strlen(file)==0 || true) return; //TODO Read TAGs
  connecttoFS(sdman,file);
//  eofHeader = false;
//  while(!eofHeader) Audio::loop();
  //netserver.requestOnChange(SDPOS, 0);
  setDefaults();
}
void resetPlayer(){
  if(!config.store.watchdog) return;
  player.resetQueue();
  player.sendCommand({PR_STOP, 0});
  player.loop();
}

#ifndef PL_QUEUE_TICKS
  #define PL_QUEUE_TICKS 0
#endif
#ifndef PL_QUEUE_TICKS_ST
  #define PL_QUEUE_TICKS_ST 15
#endif
void Player::loop() {
  if(playerQueue==NULL) return;
  playerRequestParams_t requestP;
  if(xQueueReceive(playerQueue, &requestP, isRunning()?PL_QUEUE_TICKS:PL_QUEUE_TICKS_ST)){
    switch (requestP.type){
            case PR_STOP:
      case PR_STOP_BT:
        cancelFadeIn();
        _stop(false, requestP.type == PR_STOP_BT);
        if (requestP.type == PR_STOP_BT) {
          releaseI2S();
        }
        break;
      case PR_RESTORE_I2S:
        restoreI2S();
        break;

      #if defined(USE_SD) || defined(USE_USB_HOST)
      case PR_CHANGE_MODE: {
        _changeMode(requestP.payload);
        break;
      }
      #endif
      case PR_FADE_STOP: startFadeOut((uint16_t)requestP.payload); break;
      case PR_PLAY: {
        if (requestP.payload>0) {
          config.setLastStation((uint16_t)requestP.payload);
        }
        _play((uint16_t)abs(requestP.payload), requestP.wakeDisplay);
        if (player_on_station_change) player_on_station_change(); 
        pm.on_station_change();
        break;
      }
      case PR_TOGGLE: {
        toggle();
        break;
      }
      case PR_PAUSE: {
        _toggleSDPause();
        break;
      }
                        case PR_VOL: {
        cancelFadeIn();
        _fadeOutActive = false;
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
        if (!btBridge.isSourceFadingIn()) {
          btBridge.cancelSourceFadeIn();
        }
#endif
        config.setVolume(requestP.payload);

#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
        if (config.bluetoothActive && btBridge.isSink()) {
          btBridge.setVolumeYo(requestP.payload);
        } else {
          Audio::setVolume(volToI2S(requestP.payload));
        }
#else
        Audio::setVolume(volToI2S(requestP.payload));
#endif
        break;
      }


      #ifdef USE_SD
      case PR_CHECKSD: {
        if(config.getMode()==PM_SDCARD){
          if(!sdman.cardPresent()){
            _changeMode(PM_WEB);
          }
        }
        break;
      }
      #endif
      case PR_VUTONUS: {
        if(config.vuThreshold>10) config.vuThreshold -=10;
        break;
      }
      case PR_BURL: {
      #ifdef MQTT_ROOT_TOPIC
        if(strlen(burl)>0){
          browseUrl();
        }
      #endif
        break;
      }
          
      default: break;
    }
  }
  #if defined(USE_SD) || defined(USE_USB_HOST)
  if (config.getMode() == PM_SDCARD && isRunning() && inBufferFilled() < 65536) {
    Audio::loop();
  }
#endif

  Audio::loop();

  if (_mutePinPending &&
      (uint32_t)(millis() - _mutePinStartTick) >=
          (uint32_t)config.store.muteBtDelay * 1000UL &&
      config.bluetoothPinReady()) {
    _mutePinPending = false;
    digitalWrite(MUTE_PIN, _mutePinTarget);
  }

  if(!isRunning() && _status==PLAYING && !_sdPaused) _stop(true);

  // === fade-in ===
  if (_fadeActive) {
    // отменяем только если воспроизведение не началось в течение 30 секунд
    if (!isRunning() && (millis() - _fadeStartTick) > 30000) {
      _fadeActive = false;
    } else {
      uint32_t now = millis();
      if (now - _fadeLastTick >= _fadeIntervalMs) {
        _fadeLastTick = now;
        if (_fadeCurrent < _fadeTarget) {
          _fadeCurrent++;
          config.setVolume(_fadeCurrent);
          Audio::setVolume(volToI2S(_fadeCurrent));
        } else {
          _fadeActive = false;
          config.saveVolume();
        }
      }
    }
  }

  if (_fadeOutActive) {
    uint32_t now = millis();
    uint32_t elapsed = now - _fadeOutStartTick;
    if (elapsed >= _fadeOutDurationMs) {
      _fadeOutActive = false;
      Audio::setVolume(volToI2S(0));
      _stop();
    } else if (now - _fadeOutLastTick >= 50) {
      _fadeOutLastTick = now;
      uint8_t volume = (uint8_t)((uint32_t)_fadeOutStartVolume
          * (_fadeOutDurationMs - elapsed) / _fadeOutDurationMs);
      Audio::setVolume(volToI2S(volume));
    }
  }

  if(_volTimer){
    if((millis()-_volTicks)>1500){
      config.saveVolume();
      _volTimer=false;
    }
  }
  /*
#ifdef MQTT_ROOT_TOPIC
  if(strlen(burl)>0){
    browseUrl();
  }
#endif*/
}

void Player::setOutputPins(bool isPlaying, bool bluetoothTransition) {
  if(REAL_LEDBUILTIN!=255) digitalWrite(REAL_LEDBUILTIN, LED_INVERT?!isPlaying:isPlaying);
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  const bool muteForBtSpeaker = btBridge.isSource() &&
                                (btBridge.state().status.connection == JBT_CONN_CONNECTED);
  if (muteForBtSpeaker) isPlaying = false;
#endif
  bool _ml = MUTE_LOCK?!MUTE_VAL:(isPlaying?!MUTE_VAL:MUTE_VAL);
  if(MUTE_PIN!=255) {
    _mutePinPending = false;
    if(bluetoothTransition) {
      digitalWrite(MUTE_PIN, _ml);
      _mutePinPending = true;
      _mutePinTarget = !MUTE_VAL;
      _mutePinStartTick = millis();
    } else {
      digitalWrite(MUTE_PIN, _ml);
    }
  }
}



void Player::_play(uint16_t stationId, bool wakeDisplay) {
  log_i("%s called, stationId=%d", __func__, stationId);
  const bool wasPlayingWeb = (_status == PLAYING || isRunning()) && (config.getMode() == PM_WEB);
  if (_sdPaused) Audio::pauseResume();
  _sdPaused = false;
  _fadeOutActive = false;
  _hasError=false;
  setDefaults();
  _status = STOPPED;
  setOutputPins(false);
  remoteStationName = false;
  
    if(!config.prepareForPlaying(stationId, wakeDisplay)) return;
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  const bool btSpkConnected = btBridge.isSource() && (btBridge.state().status.connection == JBT_CONN_CONNECTED);
  if (btSpkConnected || wasPlayingWeb) {
    snapVolumeZero();
  } else {
    _loadVol(config.store.volume);
  }
#else
  if (wasPlayingWeb) {
    snapVolumeZero();
  } else {
    _loadVol(config.store.volume);
  }
#endif

  bool isConnected = false;
  if(config.getMode()==PM_SDCARD && (SDC_CS!=255 || config.store.usbHostMode)){
    uint32_t resumePos = 0;
    if (config.sdResumePos > player.sd_min && config.sdResumePos < player.sd_max) {
      resumePos = config.sdResumePos - player.sd_min;
    } else if (_resumeFilePos > 0) {
      resumePos = _resumeFilePos;
    }
    isConnected = connecttoFS(sdman, config.station.url, resumePos);
    if (!isConnected && resumePos > 0) {
      // Если возобновление с позиции не удалось (например, VBR/FLAC/WAV) — запускаем трек с начала
      config.sdResumePos = 0;
      _resumeFilePos = 0;
      isConnected = connecttoFS(sdman, config.station.url, 0);
    }
  }else {
    config.saveValue(&config.store.play_mode, static_cast<uint8_t>(PM_WEB));
  }

  connproc = false;
  if(config.getMode()==PM_WEB) isConnected=connecttohost(config.station.url);
  connproc = true;
  if(isConnected){
    config.setTitle("");								// *********************************
    _status = PLAYING;
    config.configPostPlaying(stationId);
    setOutputPins(true);
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
    if (btSpkConnected) {
      if (wasPlayingWeb) {
        btBridge.triggerFadeInTo(config.store.volume, true);
      } else {
        btBridge.triggerSourceFadeIn(false);
      }
    } else if (wasPlayingWeb) {
      btBridge.triggerFadeInTo(config.store.volume, true);
    }
#else
    if (wasPlayingWeb && config.store.volume > 0) {
      startFadeIn(config.store.volume, 1);
      _fadeIntervalMs = 25;
    }
#endif

    if (player_on_start_play) player_on_start_play();
    pm.on_start_play();
  }else{

    telnet.printf("##ERROR#:\tError connecting to %.128s\n", config.station.url);
    snprintf(config.tmpBuf, sizeof(config.tmpBuf), "Error connecting to %.128s", config.station.url); setError();
    _stop(true);
  };
}

void Player::_changeMode(int mode) {
  if (config.getMode() == mode) return;
  const bool wasPlaying = _status == PLAYING || isRunning();
  if (wasPlaying) _stop(!isRunning());
  config.changeMode(mode);
  if (wasPlaying && config.getMode() == PM_WEB) {
    _play(config.store.lastStation, true);
    if (player_on_station_change) player_on_station_change();
    pm.on_station_change();
  }
}

#ifdef MQTT_ROOT_TOPIC
void Player::browseUrl(){
  _hasError=false;
  remoteStationName = true;
  config.setDspOn(1);
  resumeAfterUrl = _status==PLAYING;
  display.putRequest(PSTOP);
  setOutputPins(false);
  config.setTitle(LANG::const_PlConnect);
  if (connecttohost(burl)){
    _status = PLAYING;
    config.setTitle("");
    netserver.requestOnChange(MODE, 0);
    setOutputPins(true);
    display.putRequest(PSTART);
    if (player_on_start_play) player_on_start_play();
    pm.on_start_play();
  }else{
    telnet.printf("##ERROR#:\tError connecting to %.128s\n", burl);
    snprintf(config.tmpBuf, sizeof(config.tmpBuf), "Error connecting to %.128s", burl); setError();
    _stop(true);
  }
  //memset(burl, 0, MQTT_BURL_SIZE);
}
#endif

void Player::prev(bool wakeDisplay) {
  uint16_t lastStation = config.lastStation();
  if(config.getMode()==PM_WEB || !config.store.sdsnuffle){
    if (lastStation == 1) config.lastStation(config.playlistLength()); else config.lastStation(lastStation-1);
  }
  sendCommand({PR_PLAY, config.lastStation(), wakeDisplay});
}

void Player::next(bool wakeDisplay) {
  uint16_t lastStation = config.lastStation();
  if(config.getMode()==PM_WEB || !config.store.sdsnuffle){
    if (lastStation == config.playlistLength()) config.lastStation(1); else config.lastStation(lastStation+1);
  }else{
    config.lastStation(random(1, config.playlistLength()));
  }
  sendCommand({PR_PLAY, config.lastStation(), wakeDisplay});
}

bool Player::seekSDBy(int32_t offsetSeconds) {
  if (config.getMode() != PM_SDCARD || !isRunning() || offsetSeconds == 0) return false;
  const uint32_t duration = getAudioFileDuration();
  if (duration == 0) return false;

  const int64_t current = getAudioCurrentTime();
  int64_t target = current + offsetSeconds;
  if (target < 0) target = 0;
  const uint32_t lastSecond = duration - 1;
  if (target > lastSecond) target = lastSecond;
  if (target > UINT16_MAX) target = UINT16_MAX;

  if (!setAudioPlayTime(static_cast<uint16_t>(target))) return false;
  netserver.requestOnChange(SDPOS, 0);
  return true;
}

void Player::pauseSD() {
  sendCommand({PR_PAUSE, 0});
}

void Player::_toggleSDPause() {
  if (config.getMode() != PM_SDCARD || _status != PLAYING) return;
  if (!Audio::pauseResume()) return;
  _sdPaused = !_sdPaused;
  setOutputPins(!_sdPaused);
}

void Player::toggle() {
  if (_sdPaused) {
    sendCommand({PR_PAUSE, 0});
  } else if (_status == PLAYING) {
    sendCommand({PR_STOP, 0});
  } else {
    sendCommand({PR_PLAY, config.lastStation()});
  }
}

void Player::stepVol(bool up) {
  if (up) {
    if (config.store.volume <= 254 - config.store.volsteps) {
      setVol(config.store.volume + config.store.volsteps);
    }else{
      setVol(254);
    }
  } else {
    if (config.store.volume >= config.store.volsteps) {
      setVol(config.store.volume - config.store.volsteps);
    }else{
      setVol(0);
    }
  }
}

uint8_t Player::volToI2S(uint8_t volume) {
  int vol = map(volume, 0, 254 - config.station.ovol * 3 , 0, 254);
  if (vol > 254) vol = 254;
  if (vol < 0) vol = 0;
  return vol;
}

void Player::_loadVol(uint8_t volume) {
  setVolume(volToI2S(volume));
}

void Player::setVol(uint8_t volume) {
  _volTicks = millis();
  _volTimer = true;
  player.sendCommand({PR_VOL, volume});
}

// ============================================================
// Fade-in
// ============================================================
void Player::startFadeIn(uint8_t target, uint16_t durationSec) {
  if (target == 0 || durationSec == 0) { cancelFadeIn(); return; }
  _fadeTarget = target;
  _fadeCurrent = 0;
  _fadeActive = true;
  _fadeLastTick = millis();
  _fadeStartTick = millis();

  // интервал между шагами, чтобы уложиться в durationSec
  uint32_t totalMs = (uint32_t)durationSec * 1000UL;
  _fadeIntervalMs = totalMs / target;
  if (_fadeIntervalMs < 20) _fadeIntervalMs = 20;   // не чаще 50 раз/сек

  // немедленно ставим 0 и не сохраняем это в EEPROM
  _volTimer = false;
  config.setVolume(0);
  Audio::setVolume(volToI2S(0));
  Serial.printf("##FADE###: start -> target=%u over %us (step every %ums)\n",
                target, durationSec, _fadeIntervalMs);
}

void Player::cancelFadeIn() {
  if (!_fadeActive) return;
  _fadeActive = false;
  Serial.println("##FADE###: cancelled");
}

void Player::startFadeOut(uint16_t durationSec) {
  cancelFadeIn();
  if (durationSec < 5) durationSec = 5;
  if (!isRunning() || config.store.volume == 0) {
    _stop();
    return;
  }
  _fadeOutStartVolume = config.store.volume;
  _fadeOutStartTick = millis();
  _fadeOutLastTick = _fadeOutStartTick;
  _fadeOutDurationMs = (uint32_t)durationSec * 1000UL;
  _fadeOutActive = true;
  Serial.printf("##FADE###: timer fade-out -> %u seconds\n", durationSec);
}


void Player::releaseI2S() {
#if I2S_DOUT != 255 && !I2S_INTERNAL
  suspendI2S(I2S_BCLK, I2S_LRC, I2S_DOUT);
#endif
}

void Player::restoreI2S() {
#if I2S_DOUT != 255 && !I2S_INTERNAL
  #ifndef I2S_MCLK
    resumeI2S(I2S_BCLK, I2S_LRC, I2S_DOUT);
  #else
    resumeI2S(I2S_BCLK, I2S_LRC, I2S_DOUT, I2S_MCLK);
  #endif
  _loadVol(config.store.volume);
#endif
}



