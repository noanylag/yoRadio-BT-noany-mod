#pragma once
#include <Arduino.h>
#include "jbt_proto.h"
#include "bt_link_model.h"

class BtBridge {
public:
    void init();
    void loop();

    // Управление режимами (JBT_MODE_OFF, JBT_MODE_SINK, JBT_MODE_SOURCE)
    void setMode(jbt_mode_t mode);
    jbt_mode_t getMode() const { return (jbt_mode_t)_state.status.mode; }
    bool isSink() const { return _state.status.mode == JBT_MODE_SINK; }
    bool isSource() const { return _state.status.mode == JBT_MODE_SOURCE; }
    bool isAlive() const { return _alive; }

    // Управление воспроизведением и громкостью (шкала yoRadio 0..254)
    void setVolumeYo(uint8_t vol254);
    void sendKey(jbt_key_t key);
    void sendI2SFormat(uint32_t sampleRate, uint8_t bits = 16, uint8_t channels = 2);

        // Поиск и подключение колонок (режим Source) и видимость (Sink)
    void setPairing(bool enable);
        void scan(bool enable);
    void connect(const char* macStr);
    void disconnect();
                          void requestStatus() { _sendFrame(JBT_MSG_GET_STATUS); }
    void sendStatusToWs();
           void triggerSourceFadeIn(bool fast = false);
    void triggerSourceFadeInTo(uint8_t targetVol, bool fast = false);
    void triggerFadeInTo(uint8_t targetVol, bool fast = false);
    void cancelSourceFadeIn();


    bool isSourceFadingIn() const { return _sourceFadingIn; }


    uint16_t vuLevel = 0;


    bool isAudioActive() const { return _lastAudioMs > 0 && (uint32_t)(millis() - _lastAudioMs) < 1500UL; }

    


    const bt_link_state_t& state() const { return _state; }
    const bt_link_scan_t& scanList() const { return _scan; }

private:
    void _sendFrame(uint8_t type, const uint8_t* payload = nullptr, size_t len = 0);
    void _onFrame(const jbt_frame_t& frame);
    void _greet();

    jbt_decoder_t _decoder;
    bt_link_state_t _state;
    bt_link_scan_t _scan;
    uint8_t _seq = 0;
    bool _alive = false;
        uint32_t _lastHeardMs = 0;
    uint32_t _lastPingMs = 0;
    uint32_t _lastAudioMs = 0;
    bool _pendingWsStatus = false;
    bool _pendingPinsUpdate = false;
    uint32_t _pendingUpdateMs = 0;
      uint32_t _sourceVolBoostMs = 0;
    uint8_t _sourceVolBoostTries = 0;
         bool _sourceFadeInPending = false;
    bool _sourceFadingIn = false;
        uint8_t _fadeVolCurrent = 0;
    uint8_t _savedTargetVol = 12;
    uint32_t _fadeStepMs = 0;
    uint32_t _fadeStepIntervalMs = 90;
    uint32_t _sourceMuteStartMs = 0;



    


    jbt_mode_t _wantedMode = JBT_MODE_OFF;
};

extern BtBridge btBridge;
