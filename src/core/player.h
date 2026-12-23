#ifndef player_h
#define player_h

#if I2S_DOUT!=255 || I2S_INTERNAL
  #include "../audioI2S/Audio.h"
#else
  #include "../audioVS1053/audioVS1053Ex.h"
#endif

#ifndef MQTT_BURL_SIZE
  #define MQTT_BURL_SIZE  512
#endif

#ifndef PLQ_SEND_DELAY
  #define PLQ_SEND_DELAY pdMS_TO_TICKS(1000) //portMAX_DELAY
#endif

#define PLERR_LN        64
#define SET_PLAY_ERROR(...) {char buff[512 + 64]; sprintf(buff,__VA_ARGS__); setError(buff);}

enum playerRequestType_e : uint8_t { PR_PLAY = 1, PR_STOP = 2, PR_PREV = 3, PR_NEXT = 4, PR_VOL = 5, PR_CHECKSD = 6, PR_VUTONUS = 7, PR_BURL = 8, PR_TOGGLE = 9, PR_FADE_STOP = 10, PR_STOP_BT = 11, PR_CHANGE_MODE = 12, PR_PAUSE = 13, PR_RESTORE_I2S = 14 };

struct playerRequestParams_t
{
  playerRequestType_e type;
  int payload;
  bool wakeDisplay = true;
};

enum plStatus_e : uint8_t{ PLAYING = 1, STOPPED = 2, ERROR = 3 };		//***********************

class Player: public Audio {
  private:
    uint32_t    _volTicks;   /* delayed volume save  */
    bool        _volTimer;   /* delayed volume save  */
    uint32_t    _resumeFilePos;
    plStatus_e  _status;
    volatile bool _sdPaused = false;
    char        _plError[PLERR_LN];
    // === fade-in ===
    bool        _fadeActive;
    uint8_t     _fadeTarget;
    uint8_t     _fadeCurrent;
    uint32_t    _fadeLastTick;
	uint32_t    _fadeStartTick;
    uint16_t    _fadeIntervalMs;
    bool        _fadeOutActive;
    uint8_t     _fadeOutStartVolume;
    uint32_t    _fadeOutStartTick;
    uint32_t    _fadeOutLastTick;
    uint32_t    _fadeOutDurationMs;
    bool        _mutePinPending;
    bool        _mutePinTarget;
    uint32_t    _mutePinStartTick;
  private:
    void _stop(bool alreadyStopped = false, bool bluetoothTransition = false);
    void _toggleSDPause();
    void _changeMode(int mode);
    void _play(uint16_t stationId, bool wakeDisplay);
    void _loadVol(uint8_t volume);
    bool _hasError;
  public:
    bool lockOutput = true;
    bool resumeAfterUrl = false;
    volatile bool connproc = true;
    uint32_t sd_min, sd_max;
    #ifdef MQTT_ROOT_TOPIC
    char      burl[MQTT_BURL_SIZE];  /* buffer for browseUrl  */
    #endif
  public:
    Player();
    void init();
    void loop();

    void initHeaders(const char *file);
    void setError();
    void setError(const char *e);
    bool hasError() { return strlen(_plError)>0; }
    void sendCommand(playerRequestParams_t request);
    void resetQueue();
    #ifdef MQTT_ROOT_TOPIC
    void browseUrl();
    #endif
    bool remoteStationName = false;
    plStatus_e status() { return _status; }
    void prev(bool wakeDisplay = true);
    void next(bool wakeDisplay = true);
    bool seekSDBy(int32_t offsetSeconds);
    bool isPaused() const { return _sdPaused; }
    void pauseSD();
    void toggle();
        void stepVol(bool up);
    void setVol(uint8_t volume);
    void setAudioGainOnly(uint8_t vol254) { Audio::setVolume(volToI2S(vol254)); }
    uint8_t volToI2S(uint8_t volume);

    void stopInfo();
    void setOutputPins(bool isPlaying, bool bluetoothTransition = false);
        void setResumeFilePos(uint32_t pos) { _resumeFilePos = pos; }
    void releaseI2S();
    void restoreI2S();
    // === fade-in ===

    void startFadeIn(uint8_t target, uint16_t durationSec = 20);
    void cancelFadeIn();
    bool isFading() { return _fadeActive; }
    void startFadeOut(uint16_t durationSec);
};

extern Player player;

extern __attribute__((weak)) void player_on_start_play();
extern __attribute__((weak)) void player_on_stop_play();
extern __attribute__((weak)) void player_on_track_change();
extern __attribute__((weak)) void player_on_station_change();

#endif