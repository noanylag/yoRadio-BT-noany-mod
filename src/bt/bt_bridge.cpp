#include "bt_bridge.h"
#include "../core/options.h"
#include "../core/config.h"
#include "../core/player.h"
#include "../core/display.h"
#include "../core/netserver.h"

#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED

BtBridge btBridge;

void BtBridge::init() {
    bt_link_model_init(&_state);
    bt_link_scan_init(&_scan);
    jbt_decoder_init(&_decoder);
    Serial1.setRxBufferSize(4096);
    Serial1.begin(BT_UART_BAUD, SERIAL_8N1, BT_UART_RX, BT_UART_TX);
}

void BtBridge::_sendFrame(uint8_t type, const uint8_t* payload, size_t len) {
    uint8_t wire[JBT_WIRE_MAX];
    jbt_frame_t frame = { type, 0, _seq++, (uint16_t)len, payload };
    size_t n = jbt_frame_encode(&frame, wire, sizeof(wire));
    if (n > 0) Serial1.write(wire, n);
}

void BtBridge::_greet() {
    uint8_t payload[68];
    jbt_writer_t w;
    jbt_writer_init(&w, payload, sizeof(payload));
    jbt_put_tlv_string(&w, JBT_TAG_NAME, config.store.mdnsname);
    _sendFrame(JBT_MSG_SET_NAME, payload, w.length);

    uint8_t busCfg[2] = { (uint8_t)JBT_SINK_BUS_DRIVE, 32 };
    _sendFrame(JBT_MSG_BUS, busCfg, sizeof(busCfg));
    delay(10);

    if (_wantedMode == JBT_MODE_OFF && config.store.btSourceEnabled && !config.bluetoothActive) {

        _wantedMode = JBT_MODE_SOURCE;
    }
    if (_wantedMode != JBT_MODE_OFF) {
        setMode(_wantedMode);
        if (_wantedMode == JBT_MODE_SOURCE) {
            delay(50);
            uint32_t sr = player.getSampleRate();
            if (sr < 8000 || sr > 96000) sr = 44100;
            sendI2SFormat(sr, 32, 2);
        }
    } else {
        setMode(JBT_MODE_OFF);
    }
    _sendFrame(JBT_MSG_GET_STATUS);

}

void BtBridge::loop() {

    uint16_t maxBytes = 256;
    while (Serial1.available() && maxBytes--) {
        jbt_frame_t frame;
        if (jbt_decoder_feed(&_decoder, (uint8_t)Serial1.read(), &frame)) {
            _onFrame(frame);
        }
    }

    uint32_t now = millis();
    if (_alive && (now - _lastHeardMs > 15000)) {
        _alive = false;
        bt_link_model_init(&_state);
        _pendingPinsUpdate = true;
        _pendingWsStatus = true;
        _pendingUpdateMs = now;
    }

    if ((_pendingWsStatus || _pendingPinsUpdate) && (uint32_t)(now - _pendingUpdateMs) >= 100UL) {
                                      if (_pendingPinsUpdate) {
            _pendingPinsUpdate = false;
            const bool muteForBt = isSource() && (_state.status.connection == JBT_CONN_CONNECTED);
            config.onBtSpeakerActiveChanged(muteForBt);




            if (!config.bluetoothActive && MUTE_PIN != 255) {
                if (muteForBt) {
                    digitalWrite(MUTE_PIN, MUTE_VAL);
                } else {
                    const bool activePlay = player.isRunning();
                    const bool level = MUTE_LOCK ? !MUTE_VAL : (activePlay ? !MUTE_VAL : MUTE_VAL);
                    digitalWrite(MUTE_PIN, level);
                }
            }
                        if (display.ready()) {
                display.putRequest(DSPRSSI, netserver.getRSSI());
            }
        }
        if (_pendingWsStatus) {
            _pendingWsStatus = false;
            sendStatusToWs();
        }
    }

              if (_sourceVolBoostTries > 0 && (int32_t)(now - _sourceVolBoostMs) >= 0) {
        _sourceVolBoostTries--;
        if (isSource() && _state.status.connection == JBT_CONN_CONNECTED) {
                        if (_sourceVolBoostTries >= 2) {
                _sourceVolBoostMs = now + 200UL;
                uint8_t zeroModVol = 0;
                _sendFrame(JBT_MSG_SET_VOLUME, &zeroModVol, 1);
            } else {
                _sourceVolBoostMs = now + 600UL;
                uint8_t maxModVol = 127;
                _sendFrame(JBT_MSG_SET_VOLUME, &maxModVol, 1);
                if (_sourceFadeInPending) {
                    _sourceFadeInPending = false;
                    _sourceFadingIn = true;
                    _fadeVolCurrent = 0;
                    _fadeStepMs = now;
                    player.setMute(false);
                }
            }
                } else {
            _sourceVolBoostTries = 0;
            _sourceFadeInPending = false;
            _sourceFadingIn = false;
            player.setMute(false);
            player.setAudioGainOnly(config.store.volume);
        }
    }

                // Плавный подъём громкости до уровня, который был до подключения
    if (_sourceFadingIn && (uint32_t)(now - _fadeStepMs) >= _fadeStepIntervalMs) {
        _fadeStepMs = now;
        const uint8_t targetVol = _savedTargetVol;
        uint8_t step = targetVol > 30 ? (targetVol / 30) : 1;
        if (_fadeVolCurrent + step >= targetVol) {
            _fadeVolCurrent = targetVol;
            _sourceFadingIn = false;
        } else {
            _fadeVolCurrent += step;
        }
        player.setVol(_fadeVolCurrent);
    }



        // Если колонка не подключилась за 4 секунды — возвращаем звук на встроенный динамик
    if (_sourceFadeInPending && !_sourceFadingIn &&
        _state.status.connection != JBT_CONN_CONNECTED &&
        (uint32_t)(now - _sourceMuteStartMs) >= 4000UL) {
        _sourceFadeInPending = false;
        player.setMute(false);
        player.setVol(config.store.volume);
    }

    if (now - _lastPingMs > 2000) {
        _lastPingMs = now;
        _sendFrame(JBT_MSG_PING);
    }


}

void BtBridge::_onFrame(const jbt_frame_t& frame) {
    _lastHeardMs = millis();
    if (!_alive) {
        _alive = true;
        _greet();
    }

                if (frame.type == JBT_MSG_LEVEL) {
        if (config.bluetoothActive) {
            uint16_t left = 0, right = 0;
            if (bt_link_model_level(&frame, &left, &right)) {
                uint8_t l8 = (uint8_t)((uint32_t)left * 255U / 32768U);
                uint8_t r8 = (uint8_t)((uint32_t)right * 255U / 32768U);
                vuLevel = ((uint16_t)l8 << 8) | r8;
                if (left > 50 || right > 50) {
                    _lastAudioMs = millis();
                }
            }
        } else {
            vuLevel = 0;
        }
        return;
    }


    if (frame.type == JBT_MSG_SCAN_RESULT) {

        if (bt_link_scan_apply(&_scan, &frame)) {
            if (websocket.count() > 0 && websocket.availableForWriteAll()) {
                char mac[18];
                const auto& dev = _scan.found[_scan.count - 1];
                bt_link_address_to_text(dev.address, mac, sizeof(mac));
                char json[160];
                snprintf(json, sizeof(json), "{\"btscan\":{\"mac\":\"%s\",\"name\":\"%s\",\"rssi\":%d}}",
                         mac, dev.name, dev.rssi);
                websocket.textAll(json);
            }
        }
        return;
    }

            uint32_t changed = bt_link_model_apply(&_state, &frame);

           static uint8_t s_lastConnState = 255;
    if ((changed & BT_LINK_CHANGED_STATUS) || frame.type == JBT_MSG_STATUS) {
        const uint8_t curConn = _state.status.connection;
        if (_state.status.mode == JBT_MODE_SOURCE && curConn != s_lastConnState) {
            s_lastConnState = curConn;
            if (curConn == JBT_CONN_CONNECTED) {
                if (MUTE_PIN != 255) digitalWrite(MUTE_PIN, MUTE_VAL);
                player.snapVolumeZero();
                uint8_t zeroModVol = 0;
                _sendFrame(JBT_MSG_SET_VOLUME, &zeroModVol, 1);
                _sourceVolBoostTries = 5;
                _sourceVolBoostMs = millis() + 200UL;
                config.onBtSpeakerActiveChanged(true);
            }
        } else if (_state.status.mode != JBT_MODE_SOURCE) {
            s_lastConnState = 255;
        }



        _pendingPinsUpdate = true;
        _pendingWsStatus = true;
        _pendingUpdateMs = millis();
    }


    auto isValidMeta = [](const char* s) -> bool {

        if (!s || s[0] == '\0') return false;
        if (strcasecmp(s, "Not Provided") == 0 || strcasecmp(s, "Unknown") == 0) return false;
        if (strstr(s, "Отсутствует") != nullptr || strstr(s, "отсутствует") != nullptr) return false;
        return true;
    };

    static char s_lastBtTitle[BUFLEN] = {0};
    if (!config.bluetoothActive) {
        s_lastBtTitle[0] = '\0';
    }

    if (changed & (BT_LINK_CHANGED_TRACK | BT_LINK_CHANGED_PLAY)) {
        if (config.bluetoothActive) {
            const bool isPausedOrStopped = (changed & BT_LINK_CHANGED_PLAY) &&
                                           (_state.status.play != JBT_PLAY_PLAYING);
            if (isPausedOrStopped) {
                if (s_lastBtTitle[0] != '\0') {
                    s_lastBtTitle[0] = '\0';
                    memset(config.station.title, 0, BUFLEN);
                    display.putRequest(NEWTITLE);
                }
            } else if (_state.status.play == JBT_PLAY_PLAYING) {
                const bool hasArtist = isValidMeta(_state.artist);
                const bool hasTitle  = isValidMeta(_state.title);
                char fullTitle[BUFLEN] = {0};
                if (hasArtist && hasTitle) {
                    snprintf(fullTitle, sizeof(fullTitle), "%s - %s", _state.artist, _state.title);
                } else if (hasTitle) {
                    strlcpy(fullTitle, _state.title, sizeof(fullTitle));
                } else if (hasArtist) {
                    strlcpy(fullTitle, _state.artist, sizeof(fullTitle));
                }
                if (fullTitle[0] != '\0' && strcmp(s_lastBtTitle, fullTitle) != 0) {
                    strlcpy(s_lastBtTitle, fullTitle, sizeof(s_lastBtTitle));
                    config.setTitle(fullTitle);
                }
            }
        }
    }

            // 2. Синхронизация громкости с кнопок телефона (только в режиме приёма Sink)
    if (changed & BT_LINK_CHANGED_VOLUME) {
        if (config.bluetoothActive && isSink()) {
            uint8_t yoVol = (uint8_t)(((uint16_t)_state.status.volume * 254 + 63) / 127);
            if (abs((int)yoVol - (int)config.store.volume) > 2) {
                config.setVolume(yoVol);
            }
        } else if (isSource() && _state.status.volume < 120) {
            uint8_t maxModVol = 127;
            _sendFrame(JBT_MSG_SET_VOLUME, &maxModVol, 1);
        }
    }




    // 3. Кнопки с BT-колонки (только при активном подключении)
    if ((changed & BT_LINK_CHANGED_KEY) && _state.status.connection == JBT_CONN_CONNECTED) {
        switch ((jbt_key_t)_state.key) {
            case JBT_KEY_NEXT:        player.next(); break;
            case JBT_KEY_PREV:        player.prev(); break;
            case JBT_KEY_VOLUME_UP:   player.stepVol(true); break;
            case JBT_KEY_VOLUME_DOWN: player.stepVol(false); break;
            default: break;
        }
    }

    // 4. Перезагрузка модуля WROVER
    if ((changed & BT_LINK_CHANGED_EVENT) && _state.event == JBT_EVENT_BOOTED) {
        bt_link_model_init(&_state);
        _greet();
    }
}

void BtBridge::setMode(jbt_mode_t mode) {
    _wantedMode = mode;
    uint8_t m = (uint8_t)mode;
    _sendFrame(JBT_MSG_SET_MODE, &m, 1);

    if (mode == JBT_MODE_SINK) {
        delay(20);
        uint8_t pair = 1;
        _sendFrame(JBT_MSG_PAIRING, &pair, 1);
        if (_sourceFadeInPending || _sourceFadingIn) {
            _sourceFadeInPending = false;
            _sourceFadingIn = false;
            player.setMute(false);
            player.setVol(config.store.volume);
        }
                setVolumeYo(config.store.volume);
    } else if (mode == JBT_MODE_SOURCE) {
        uint8_t zeroModVol = 0;
        _sendFrame(JBT_MSG_SET_VOLUME, &zeroModVol, 1);
    } else {





        if (_sourceFadeInPending || _sourceFadingIn) {
            _sourceFadeInPending = false;
            _sourceFadingIn = false;
            player.setMute(false);
            player.setVol(config.store.volume);
        }
    }




}

void BtBridge::setPairing(bool enable) {
    uint8_t on = enable ? 1 : 0;
    _sendFrame(JBT_MSG_PAIRING, &on, 1);
}

void BtBridge::setVolumeYo(uint8_t vol254) {
    uint8_t modVol = (uint8_t)(((uint16_t)vol254 * 127 + 127) / 254);
    _sendFrame(JBT_MSG_SET_VOLUME, &modVol, 1);
}

void BtBridge::sendKey(jbt_key_t key) {
    uint8_t k = (uint8_t)key;
    _sendFrame(JBT_MSG_PASSTHROUGH, &k, 1);
}

void BtBridge::sendI2SFormat(uint32_t sampleRate, uint8_t bits, uint8_t channels) {
    uint8_t payload[6];
    jbt_writer_t w;
    jbt_writer_init(&w, payload, sizeof(payload));
    jbt_put_u32(&w, sampleRate);
    jbt_put_u8(&w, bits);
    jbt_put_u8(&w, channels);
    _sendFrame(JBT_MSG_I2S_FORMAT, payload, w.length);
}

void BtBridge::scan(bool enable) {
    if (enable) bt_link_scan_init(&_scan);
    uint8_t on = enable ? 1 : 0;
    _sendFrame(JBT_MSG_SCAN, &on, 1);
}

void BtBridge::connect(const char* macStr) {
    uint8_t addr[6];
    if (bt_link_address_from_text(macStr, addr)) {
        _sendFrame(JBT_MSG_CONNECT, addr, 6);
    }
}

void BtBridge::disconnect() {
    _sendFrame(JBT_MSG_DISCONNECT);
}
void BtBridge::triggerSourceFadeIn(bool fast) {
    triggerSourceFadeInTo(config.store.volume, fast);
}

void BtBridge::triggerSourceFadeInTo(uint8_t targetVol, bool fast) {
    if (!isSource()) return;
    _savedTargetVol = targetVol > 0 ? targetVol : 12;
    _fadeStepIntervalMs = fast ? 30UL : 90UL;
    player.snapVolumeZero();
    _sourceFadeInPending = true;
    _sourceFadingIn = false;
    if (_sourceVolBoostTries == 0) {
        _sourceVolBoostTries = 1;
        _sourceVolBoostMs = millis() + 350UL;
    }
}
void BtBridge::triggerFadeInTo(uint8_t targetVol, bool fast) {
    _savedTargetVol = targetVol > 0 ? targetVol : 12;
    _fadeStepIntervalMs = fast ? 30UL : 90UL;
    player.snapVolumeZero();
    _sourceFadeInPending = false;
    _sourceFadingIn = true;
    _fadeVolCurrent = 0;
    _fadeStepMs = millis();
    player.setMute(false);
}

void BtBridge::cancelSourceFadeIn() {
    _sourceFadeInPending = false;
    _sourceFadingIn = false;
    player.setMute(false);
}

void BtBridge::sendStatusToWs() {
    if (websocket.count() == 0 || !websocket.availableForWriteAll()) return;
    char mac[18] = {0};
    bt_link_address_to_text(_state.status.peer, mac, sizeof(mac));
    char json[200];
    snprintf(json, sizeof(json),
             "{\"btsource\":%d,\"btconn\":%d,\"btpeer\":\"%s\",\"btmac\":\"%s\"}",
             (_state.status.mode == JBT_MODE_SOURCE || config.store.btSourceEnabled) ? 1 : 0,
             _state.status.connection == JBT_CONN_CONNECTED ? 1 : 0,
             _state.peer_name, mac);
    websocket.textAll(json);
}

#endif
