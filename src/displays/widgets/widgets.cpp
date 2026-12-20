#include "../../core/options.h"
#if DSP_MODEL!=DSP_DUMMY
#include "../dspcore.h"
#include "Arduino.h"
#include <math.h>
#include "widgets.h"
#include "../../core/player.h"    //  for VU widget
#include "../../core/network.h"   //  for Clock widget
#include "../../core/config.h"
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
#include "../../bt/bt_bridge.h"
#endif
#include "../tools/l10n.h"
#include "../tools/psframebuffer.h"


/************************
      FILL WIDGET
 ************************/
void FillWidget::init(FillConfig conf, uint16_t bgcolor){
  Widget::init(conf.widget, bgcolor, bgcolor);
  _width = conf.width;
  _height = conf.height;
  
}

void FillWidget::_draw(){
  if(!_active) return;
  dsp.fillRect(_config.left, _config.top, _width, _height, _bgcolor);
}

void FillWidget::setHeight(uint16_t newHeight){
  _height = newHeight;
  //_draw();
}
/************************
      TEXT WIDGET
 ************************/
TextWidget::~TextWidget() {
  free(_text);
  free(_oldtext);
}

void TextWidget::_charSize(uint8_t textsize, uint8_t& width, uint16_t& height){
#ifndef DSP_LCD
  width = textsize * CHARWIDTH;
  height = textsize * CHARHEIGHT;
#else
  width = 1;
  height = 1;
#endif
}

void TextWidget::init(WidgetConfig wconf, uint16_t buffsize, bool uppercase, uint16_t fgcolor, uint16_t bgcolor) {
  Widget::init(wconf, fgcolor, bgcolor);
  _buffsize = buffsize;
  _text = (char *) malloc(sizeof(char) * _buffsize);
  memset(_text, 0, _buffsize);
  _oldtext = (char *) malloc(sizeof(char) * _buffsize);
  memset(_oldtext, 0, _buffsize);
  _charSize(_config.textsize, _charWidth, _textheight);
  _textwidth = _oldtextwidth = _oldleft = 0;
  _uppercase = uppercase;
}

void TextWidget::setText(const char* txt) {
  strlcpy(_text, utf8Rus(txt, _uppercase), _buffsize);
  _textwidth = strlen(_text) * _charWidth;
  if (strcmp(_oldtext, _text) == 0) return;
  if (_active) dsp.fillRect(_oldleft == 0 ? _realLeft() : min(_oldleft, _realLeft()),  _config.top, max(_oldtextwidth, _textwidth), _textheight, _bgcolor);
  _oldtextwidth = _textwidth;
  _oldleft = _realLeft();
  if (_active) _draw();
}

void TextWidget::setText(int val, const char *format){
  char buf[_buffsize];
  snprintf(buf, _buffsize, format, val);
  setText(buf);
}

void TextWidget::setText(const char* txt, const char *format){
  char buf[_buffsize];
  snprintf(buf, _buffsize, format, txt);
  setText(buf);
}

uint16_t TextWidget::_realLeft(bool w_fb) {
  uint16_t realwidth = (_width>0 && w_fb)?_width:dsp.width();
  switch (_config.align) {
    case WA_CENTER: return (realwidth - _textwidth) / 2; break;
    case WA_RIGHT: return (realwidth - _textwidth - (!w_fb?_config.left:0)); break;
    default: return !w_fb?_config.left:0; break;
  }
}

void TextWidget::_draw() {
  if(!_active) return;
  dsp.setTextColor(_fgcolor, _bgcolor);
  dsp.setCursor(_realLeft(), _config.top);
  dsp.setFont();
  dsp.setTextSize(_config.textsize);
  dsp.print(_text);
  strlcpy(_oldtext, _text, _buffsize);
}

/************************
      SCROLL WIDGET
 ************************/
ScrollWidget::ScrollWidget(const char* separator, ScrollConfig conf, uint16_t fgcolor, uint16_t bgcolor) {
  init(separator, conf, fgcolor, bgcolor);
}

ScrollWidget::~ScrollWidget() {
  free(_fb);
  free(_sep);
  free(_window);
}

void ScrollWidget::init(const char* separator, ScrollConfig conf, uint16_t fgcolor, uint16_t bgcolor) {
  TextWidget::init(conf.widget, conf.buffsize, conf.uppercase, fgcolor, bgcolor);
  _sep = (char *) malloc(sizeof(char) * 4);
  memset(_sep, 0, 4);
  snprintf(_sep, 4, " %.*s ", 1, separator);
  _x = conf.widget.left;
  _startscrolldelay = conf.startscrolldelay;
  _scrolldelta = conf.scrolldelta;
  _scrolltime = conf.scrolltime;
  _charSize(_config.textsize, _charWidth, _textheight);
  _sepwidth = strlen(_sep) * _charWidth;
  _width = conf.width;
  _backMove.width = _width;
  _window = (char *) malloc(sizeof(char) * (MAX_WIDTH / _charWidth + 1));
  memset(_window, 0, (MAX_WIDTH / _charWidth + 1));  // +1?
  _doscroll = false;
  #ifdef PSFBUFFER
  _fb = new psFrameBuffer(dsp.width(), dsp.height());
  uint16_t _rl = (_config.align==WA_CENTER)?(dsp.width()-_width)/2:_config.left;
  _fb->begin(&dsp, _rl, _config.top, _width, _textheight, _bgcolor);
  #endif
}

void ScrollWidget::_setTextParams() {
  if (_config.textsize == 0) return;
  if(_fb->ready()){
  #ifdef PSFBUFFER
    _fb->setTextSize(_config.textsize);
    _fb->setTextColor(_fgcolor, _bgcolor);
  #endif
  }else{
    dsp.setTextSize(_config.textsize);
    dsp.setTextColor(_fgcolor, _bgcolor);
  }
}

bool ScrollWidget::_checkIsScrollNeeded() {
  return _textwidth > _width;
}

void ScrollWidget::setText(const char* txt) {
  strlcpy(_text, utf8Rus(txt, _uppercase), _buffsize - 1);
  if (strcmp(_oldtext, _text) == 0) return;
  _textwidth = strlen(_text) * _charWidth;
  _x = _fb->ready()?0:_config.left;
  _doscroll = _checkIsScrollNeeded();
  if (dsp.getScrollId() == this) dsp.setScrollId(NULL);
  _scrolldelay = millis();
  if (_active) {
    _setTextParams();
    if (_doscroll) {
      if(_fb->ready()){
      #ifdef PSFBUFFER
        _fb->fillRect(0, 0, _width, _textheight, _bgcolor);
        _fb->setCursor(0, 0);
        snprintf(_window, _width / _charWidth + 1, "%s", _text); //TODO
        _fb->print(_window);
        _fb->display();
      #endif
      } else {
        dsp.fillRect(_config.left,  _config.top, _width, _textheight, _bgcolor);
        dsp.setCursor(_config.left, _config.top);
        snprintf(_window, _width / _charWidth + 1, "%s", _text); //TODO
        dsp.setClipping({_config.left, _config.top, _width, _textheight});
        dsp.print(_window);
        dsp.clearClipping();
      }
    } else {
      if(_fb->ready()){
      #ifdef PSFBUFFER
        _fb->fillRect(0, 0, _width, _textheight, _bgcolor);
        _fb->setCursor(_realLeft(true), 0);
        _fb->print(_text);
        _fb->display();
      #endif
      } else {
        dsp.fillRect(_config.left, _config.top, _width, _textheight, _bgcolor);
        dsp.setCursor(_realLeft(), _config.top);
        //dsp.setClipping({_config.left, _config.top, _width, _textheight});
        dsp.print(_text);
        //dsp.clearClipping();
      }
    }
    strlcpy(_oldtext, _text, _buffsize);
  }
}

void ScrollWidget::setText(const char* txt, const char *format){
  char buf[_buffsize];
  snprintf(buf, _buffsize, format, txt);
  setText(buf);
}

void ScrollWidget::loop() {
  if(_locked) return;
  if (!_doscroll || _config.textsize == 0 || (dsp.getScrollId() != NULL && dsp.getScrollId() != this)) return;
  uint16_t fbl = _fb->ready()?0:_config.left;
  if (_checkDelay(_x == fbl ? _startscrolldelay : _scrolltime, _scrolldelay)) {
    _calcX();
    if (_active) _draw();
  }
}

void ScrollWidget::_clear(){
  if(_fb->ready()){
    #ifdef PSFBUFFER
    _fb->fillRect(0, 0, _width, _textheight, _bgcolor);
    _fb->display();
    #endif
  } else {
    dsp.fillRect(_config.left, _config.top, _width, _textheight, _bgcolor);
  }
}

void ScrollWidget::_draw() {
  if(!_active || _locked) return;
  _setTextParams();
  if (_doscroll) {
    uint16_t fbl = _fb->ready()?0:_config.left;
    uint16_t _newx = fbl - _x;
    const char* _cursor = _text + _newx / _charWidth;
    uint16_t hiddenChars = _cursor - _text;
    uint8_t addChars = _fb->ready()?2:1;
    if (hiddenChars < strlen(_text)) {
    //TODO
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wformat-truncation="
      snprintf(_window, _width / _charWidth + addChars, "%s%s%s", _cursor, _sep, _text);
    #pragma GCC diagnostic pop
    } else {
      const char* _scursor = _sep + (_cursor - (_text + strlen(_text)));
      snprintf(_window, _width / _charWidth + addChars, "%s%s", _scursor, _text);
    }
    if(_fb->ready()){
    #ifdef PSFBUFFER
      _fb->fillRect(0, 0, _width, _textheight, _bgcolor);
      _fb->setCursor(_x + hiddenChars * _charWidth, 0);
      _fb->print(_window);
      _fb->display();
    #endif
    } else {
      dsp.setCursor(_x + hiddenChars * _charWidth, _config.top);
      dsp.setClipping({_config.left, _config.top, _width, _textheight});
      dsp.print(_window);
      #ifndef DSP_LCD
        dsp.print(" ");
      #endif
      dsp.clearClipping();
    }
  } else {
    if(_fb->ready()){
    #ifdef PSFBUFFER
      _fb->fillRect(0, 0, _width, _textheight, _bgcolor);
      _fb->setCursor(_realLeft(true), 0);
      _fb->print(_text);
      _fb->display();
    #endif
    } else {
      dsp.fillRect(_config.left, _config.top, _width, _textheight, _bgcolor);
      dsp.setCursor(_realLeft(), _config.top);
      dsp.setClipping({_realLeft(), _config.top, _width, _textheight});
      dsp.print(_text);
      dsp.clearClipping();
    }
  }
}

void ScrollWidget::_calcX() {
  if (!_doscroll || _config.textsize == 0) return;
  _x -= _scrolldelta;
  uint16_t fbl = _fb->ready()?0:_config.left;
  if (-_x > _textwidth + _sepwidth - fbl) {
    _x = fbl;
    dsp.setScrollId(NULL);
  } else {
    dsp.setScrollId(this);
  }
}

bool ScrollWidget::_checkDelay(int m, uint32_t &tstamp) {
  if (millis() - tstamp > m) {
    tstamp = millis();
    return true;
  } else {
    return false;
  }
}

void ScrollWidget::_reset(){
  dsp.setScrollId(NULL);
  _x = _fb->ready()?0:_config.left;
  _scrolldelay = millis();
  _doscroll = _checkIsScrollNeeded();
  #ifdef PSFBUFFER
  _fb->freeBuffer();
  uint16_t _rl = (_config.align==WA_CENTER)?(dsp.width()-_width)/2:_config.left;
  _fb->begin(&dsp, _rl, _config.top, _width, _textheight, _bgcolor);
  #endif
}

/************************
      SLIDER WIDGET
 ************************/
void SliderWidget::init(FillConfig conf, uint16_t fgcolor, uint16_t bgcolor, uint32_t maxval, uint16_t oucolor) {
  Widget::init(conf.widget, fgcolor, bgcolor);
  _width = conf.width; _height = conf.height; _outlined = conf.outlined; _oucolor = oucolor, _max = maxval;
  _oldvalwidth = _value = 0;
}

void SliderWidget::setValue(uint32_t val) {
  _value = val;
  if (_active && !_locked) _drawslider();

}

void SliderWidget::_drawslider() {
  uint16_t valwidth = map(_value, 0, _max, 0, _width - _outlined * 2);
  if (_oldvalwidth == valwidth) return;
  dsp.fillRect(_config.left + _outlined + min(valwidth, _oldvalwidth), _config.top + _outlined, abs(_oldvalwidth - valwidth), _height - _outlined * 2, _oldvalwidth > valwidth ? _bgcolor : _fgcolor);
  _oldvalwidth = valwidth;
}

void SliderWidget::_draw() {
  if(_locked) return;
  _clear();
  if(!_active) return;
  if (_outlined) dsp.drawRect(_config.left, _config.top, _width, _height, _oucolor);
  uint16_t valwidth = map(_value, 0, _max, 0, _width - _outlined * 2);
  dsp.fillRect(_config.left + _outlined, _config.top + _outlined, valwidth, _height - _outlined * 2, _fgcolor);
}

void SliderWidget::_clear() {
//  _oldvalwidth = 0;
  dsp.fillRect(_config.left, _config.top, _width, _height, _bgcolor);
}
void SliderWidget::_reset() {
  _oldvalwidth = 0;
}
/************************
      VU WIDGET		idea Witaliy76	https://github.com/Witaliy76/Yoradio_RGB_Panel
 ************************/
//VU-���� EXPERIMENTAL
static uint32_t holdTimeL = 1500; // ����� ��������� ���� ��� ������ ������ (��, ��� 500 ��)
static uint32_t holdTimeR = 1500; // ����� ��������� ���� ��� ������� ������ (��, ��� 500 ��)
// Единый переключатель пресетов АРУ для всех индикаторов (заготовка для веб-интерфейса):
//   1 = Джаз / Вокал / Классика (мягкое удержание, бережная динамика)
//   2 = Универсальный / Поп / Рок (сбалансированная работа по умолчанию)
//   3 = Электроника / Клубная музыка (быстрый отклик на бас, яркие пики)
static inline uint8_t getVuAgcPreset() {
  return constrain(config.store.vuAgcPreset, static_cast<uint8_t>(1), static_cast<uint8_t>(3));
}

static inline float getVuSensitivityScale() {
  return constrain(config.store.vuSensitivity, static_cast<uint8_t>(50), static_cast<uint8_t>(130)) / 100.0f;
}



#if !defined(DSP_LCD) && !defined(DSP_OLED)
VuWidget::~VuWidget() {
  delete _canvas;
}

void VuWidget::init(WidgetConfig wconf, VUBandsConfig bands, uint16_t vumaxcolor, uint16_t vumincolor, uint16_t bgcolor) {
  Widget::init(wconf, bgcolor, bgcolor);
  _lastDraw = 0;
  _vumaxcolor = vumaxcolor;
  _vumidcolor = config.theme.vumid; 	//  �� �������
  _vumincolor = vumincolor;
  _bands = bands;
  _canvas = new Canvas(_bands.width * 2 + _bands.space, _bands.height);
  if (!_canvas || !_canvas->getBuffer()) {
    Serial.println("##[ERROR]#\tFailed to allocate VU meter canvas");
    delete _canvas;
    _canvas = nullptr;
  }
//  _canvas = new Canvas(_config.align ? (_bands.width * 2 + _bands.space) : _bands.width, _bands.height);
}

void VuWidget::_draw(){
  if(!_active || _locked || !_canvas || !_canvas->getBuffer()) return;
  static float measL = 0, measR = 0;
  static uint8_t peakHoldL = 0, peakHoldR = 0;
  static uint32_t peakHoldTimeL = 0, peakHoldTimeR = 0;
  uint8_t numBands = _bands.perheight;

  float currentFade;
  if (config.store.vufadespeed > 0) {
    currentFade = config.store.vufadespeed;
  } else {
    currentFade = _bands.fadespeed;
  }

#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  uint16_t vulevel = config.bluetoothActive ? btBridge.vuLevel : player.getVUlevel();
#else
  uint16_t vulevel = player.getVUlevel();
#endif

  // ************** Начало блока автоуровня ************************************************
  static float currentMax = 1.0f;
  static float gain = 1.0f;

  uint8_t rawL = (vulevel >> 8) & 0xFF;
  uint8_t rawR = vulevel & 0xFF;
  
  // 1. Поиск пика в текущем кадре
  uint8_t frameMax = (rawL > rawR) ? rawL : rawR;
  if (frameMax > currentMax) { currentMax = frameMax; }

  // 2. Параметры АРУ в зависимости от выбранного жанрового пресета (vuAgcPreset: 1, 2 или 3)
  const uint8_t vuAgcPreset = getVuAgcPreset();
  const float barDecayRate  = (vuAgcPreset == 1) ? 0.015f : (vuAgcPreset == 3 ? 0.060f : 0.030f);
  const float barTargetTop  = (vuAgcPreset == 1) ? 162.0f : (vuAgcPreset == 3 ? 205.0f : 180.0f);
  const float barGainSmooth = (vuAgcPreset == 1) ? 0.03f  : (vuAgcPreset == 3 ? 0.09f  : 0.05f);

  // 3. Медленное снижение пика, чтобы не задирать уровень в паузах
  if (currentMax > 1.0f) { currentMax = max(1.0f, currentMax - barDecayRate); }

  // 4. Целевой уровень под выбранный пресет (по умолчанию 180 — граница жёлтого и красного секторов)
  float targetGain = barTargetTop / (currentMax + 1.0f); 
  if (targetGain > 3.2f) targetGain = 3.2f; // Ограничиваем макс. разгон
  if (targetGain < 1.0f) targetGain = 1.0f;

  // Плавное изменение коэффициента усиления
  gain = (gain * (1.0f - barGainSmooth)) + (targetGain * barGainSmooth);

  // 5. Применение усиления и масштабирование под количество полос
  uint16_t boostedL = (uint16_t)(rawL * gain);
  uint16_t boostedR = (uint16_t)(rawR * gain);

  if (boostedL > 255) boostedL = 255;
  if (boostedR > 255) boostedR = 255;

  uint8_t activeL = numBands * boostedL / 255;
  uint8_t activeR = numBands * boostedR / 255;
  // **************** Конец блока автоуровня ****************************************************

  // --- Peak Hold ---
  if (peakHoldL > 0 && activeL >= peakHoldL) {
    peakHoldL = activeL;
    peakHoldTimeL = millis();
  } else if (activeL > 0 && activeL > peakHoldL) {
    peakHoldL = activeL;
    peakHoldTimeL = millis();
  } else if (millis() - peakHoldTimeL > holdTimeL && peakHoldL > 0) {
    peakHoldL = 0;
  }
  if (peakHoldR > 0 && activeR >= peakHoldR) {
    peakHoldR = activeR;
    peakHoldTimeR = millis();
  } else if (activeR > 0 && activeR > peakHoldR) {
    peakHoldR = activeR;
    peakHoldTimeR = millis();
  } else if (millis() - peakHoldTimeR > holdTimeR && peakHoldR > 0) {
    peakHoldR = 0;
  }
  // --- Конец Peak Hold ---

  // Левый канал
  if (activeL >= measL) {
    measL = activeL;
  } else {
    if (measL > currentFade * 0.1f) measL -= (currentFade * 0.1f);
    else measL = 0;
    if (measL < activeL) measL = activeL;
  }
  // Правый канал
  if (activeR >= measR) {
    measR = activeR;
  } else {
    if (measR > currentFade * 0.1f) measR -= (currentFade * 0.1f);
    else measR = 0;
    if (measR < activeR) measR = activeR;
  }


  if(measL>numBands) measL=numBands;
  if(measR>numBands) measR=numBands;


  // ���� �������� VU-���� ������ fading peakHold � ����� peakHold
  if (measL >= peakHoldL) peakHoldL = measL;
  if (measR >= peakHoldR) peakHoldR = measR;

  // ������� �������
  _canvas->fillRect(0, 0, _bands.width * 2 + _bands.space, _bands.height, _bgcolor);

  // ����� � ������ ������ (��������)
  uint8_t redBands = std::max(2, numBands / 5);
  uint8_t BandsWidht = _bands.width / numBands - _bands.vspace;
  uint8_t BandsHeight = _bands.height / numBands - _bands.vspace;
  uint8_t spacecorrect = _bands.width - BandsWidht * numBands - _bands.vspace * (numBands-1);	// ��������� ������ ����������

   if(_config.align){											// ���� WA_CENTER ��� WA_RIGHT - �������������
      #ifndef BOOMBOX_STYLE															// Studio
         BandsWidht = _bands.width*2 / numBands - _bands.vspace;
            int yR = (_bands.height + _bands.space)/2 - 1;
         for (uint8_t i = 0; i < numBands; ++i) {
           int xLR = i * (BandsWidht + _bands.vspace);
           uint16_t colorLR = (i >= 4*redBands) ? _vumaxcolor : (i >= 3*redBands) ? _vumidcolor : _vumincolor;
           _canvas->fillRect(xLR, 0, BandsWidht, (_bands.height - _bands.space/2)/2, i < measL ? colorLR : _bgcolor);
           _canvas->fillRect(xLR, yR, BandsWidht, (_bands.height - _bands.space/2)/2, i < measR ? colorLR : _bgcolor);
         }
      #else																			// Boomboks
         for (uint8_t i = 0; i < numBands; ++i) {
           int xL = spacecorrect + (numBands-1 - i) * (BandsWidht + _bands.vspace);
           int xR = _bands.width + _bands.space + i * (BandsWidht + _bands.vspace);
           uint16_t colorLR = (i >= 4*redBands) ? _vumaxcolor : (i >= 3*redBands) ? _vumidcolor : _vumincolor;
           _canvas->fillRect(xL, 0, BandsWidht, _bands.height, i < measL ? colorLR : _bgcolor);
           _canvas->fillRect(xR, 0, BandsWidht, _bands.height, i < measR ? colorLR : _bgcolor);
         }
      #endif
   }else{													// ����� WA_LEFT - Standart (�����������)
           int xR = _bands.width + _bands.space;
         for (uint8_t i = 0; i < numBands; ++i) {
           int yLR = (numBands - i) * (BandsHeight + _bands.vspace);
           uint16_t colorLR = (i >= 4*redBands) ? _vumaxcolor : (i >= 3*redBands) ? _vumidcolor : _vumincolor;
           _canvas->fillRect(0, yLR, _bands.width, BandsHeight, i < measL ? colorLR : _bgcolor);
           _canvas->fillRect(xR, yLR, _bands.width, BandsHeight, i < measR ? colorLR : _bgcolor);
         }
   }

  // --- Peak Hold ---
  uint16_t peakColorL = (peakHoldL > 4*redBands) ? _vumaxcolor : (peakHoldL > 3*redBands) ? _vumidcolor : _vumincolor;
  uint16_t peakColorR = (peakHoldR > 4*redBands) ? _vumaxcolor : (peakHoldR > 3*redBands) ? _vumidcolor : _vumincolor;

  // Fading (плавное угасание пика синхронно с dynamicHoldMs)
  float fadeL = 1.0f - float(millis() - peakHoldTimeL) / holdTimeL;
  if (fadeL < 0.2f) fadeL = 0.2f;
  float fadeR = 1.0f - float(millis() - peakHoldTimeR) / holdTimeR;
  if (fadeR < 0.2f) fadeR = 0.2f;



  auto fadeColor = [](uint16_t color, float fade) -> uint16_t {
    uint8_t r = ((color >> 11) & 0x1F) * fade;
    uint8_t g = ((color >> 5) & 0x3F) * fade;
    uint8_t b = (color & 0x1F) * fade;
    return ((r & 0x1F) << 11) | ((g & 0x3F) << 5) | (b & 0x1F);
  };

  uint16_t fadedPeakColorL = fadeColor(peakColorL, fadeL);
  uint16_t fadedPeakColorR = fadeColor(peakColorR, fadeR);

  if(_config.align){																// ���� �������������
     #ifndef BOOMBOX_STYLE															// Studio
         BandsWidht = _bands.width*2 / numBands - _bands.vspace;
//         peakColorL = (peakHoldL < redBands) ? _vumaxcolor : (peakHoldL < 3*redBands) ? _vumidcolor : _vumincolor;
         if (peakHoldL > 0 && peakHoldL <= numBands) {
           int x = (peakHoldL-1) * (BandsWidht + _bands.vspace) + BandsWidht/2;
           _canvas->fillRect(x, 0, BandsWidht/2, (_bands.height-2)/2, fadedPeakColorL);
         }
         if (peakHoldR > 0 && peakHoldR <= numBands) {
           int x = (peakHoldR-1) * (BandsWidht + _bands.vspace) + BandsWidht/2;
           int yR = (_bands.height + _bands.space)/2 - 1;
           _canvas->fillRect(x, yR, BandsWidht/2, (_bands.height-2)/2, fadedPeakColorR);
         }
     #else																			// Boomboks
         if (peakHoldL > 0 && peakHoldL <= numBands) {
           int xL = spacecorrect + (numBands - peakHoldL+1) * (BandsWidht + _bands.vspace) - BandsWidht;
           _canvas->fillRect(xL, 0, BandsWidht/2, _bands.height, fadedPeakColorL);
         }
         if (peakHoldR > 0 && peakHoldR <= numBands) {
           int xR = _bands.width + _bands.space + (peakHoldR-1) * (BandsWidht + _bands.vspace) + BandsWidht/2;
           _canvas->fillRect(xR, 0, BandsWidht/2, _bands.height, fadedPeakColorR);
         }
     #endif
  }else{																		// ����� - Standart (�����������)
         if (peakHoldL > 0 && peakHoldL <= numBands) {
           int yL = (numBands - peakHoldL+1) * (BandsHeight + _bands.vspace) - BandsWidht;
           _canvas->fillRect(0, yL, _bands.width, BandsHeight/2, fadedPeakColorL);
         }
         if (peakHoldR > 0 && peakHoldR <= numBands) {
           int xR = _bands.width + _bands.space;
           int yR = (numBands - peakHoldR+1) * (BandsHeight + _bands.vspace) - BandsWidht;
           _canvas->fillRect(xR, yR, _bands.width, BandsHeight/2, fadedPeakColorR);
         }
  }

  // ���������� �������
  dsp.drawRGBBitmap(_config.left, _config.top, _canvas->getBuffer(), _bands.width * 2 + _bands.space, _bands.height);
}

void VuWidget::loop(){
  if (!_active || _locked) return;
  const uint32_t now = millis();
#if DSP_MODEL==DSP_NV3007_142
  constexpr uint32_t frameInterval = 40;
#else
  constexpr uint32_t frameInterval = 10;
#endif
  if (now - _lastDraw < frameInterval) return;
  _lastDraw = now;
  _draw();
}

void VuWidget::clearArea(){
  dsp.fillRect(0, _config.top, dsp.width(), _bands.height, _bgcolor);
}

void VuWidget::_clear(){
  dsp.fillRect(_config.left, _config.top, _bands.width * 2 + _bands.space, _bands.height, _bgcolor);
}
#else // DSP_LCD
VuWidget::~VuWidget() { }
void VuWidget::init(WidgetConfig wconf, VUBandsConfig bands, uint16_t vumaxcolor, uint16_t vumincolor, uint16_t bgcolor) {
  Widget::init(wconf, bgcolor, bgcolor);
}
void VuWidget::_draw(){ }
void VuWidget::loop(){ }
void VuWidget::clearArea(){ }
void VuWidget::_clear(){ }
#endif

static uint16_t blendRGB565(uint16_t first, uint16_t second, float amount) {
  const uint8_t red = ((first >> 11) & 0x1F) * (1.0f - amount) + ((second >> 11) & 0x1F) * amount;
  const uint8_t green = ((first >> 5) & 0x3F) * (1.0f - amount) + ((second >> 5) & 0x3F) * amount;
  const uint8_t blue = (first & 0x1F) * (1.0f - amount) + (second & 0x1F) * amount;
  return (red << 11) | (green << 5) | blue;
}

/** Loads a raw RGB565 asset from SPIFFS into PSRAM (or heap fallback). */
static bool loadRgb565Asset(const char* path, uint16_t srcW, uint16_t srcH,
                            uint16_t** outPixels, const char* label) {
  File file = SPIFFS.open(path, FILE_READ);
  const size_t imageBytes = static_cast<size_t>(srcW) * srcH * sizeof(uint16_t);
  if (!file || file.size() != imageBytes) {
    Serial.printf("##[ERROR]#\t%s background is missing or has an invalid size\n", label);
    file.close();
    return false;
  }

  uint16_t* pixels = static_cast<uint16_t*>(psramInit() ? ps_malloc(imageBytes) : nullptr);
  if (!pixels) pixels = static_cast<uint16_t*>(malloc(imageBytes));
  if (!pixels) {
    Serial.printf("##[ERROR]#\tNot enough memory for %s background\n", label);
    file.close();
    return false;
  }

  if (file.read(reinterpret_cast<uint8_t*>(pixels), imageBytes) != imageBytes) {
    Serial.printf("##[ERROR]#\tFailed to read %s background\n", label);
    free(pixels);
    file.close();
    return false;
  }
  file.close();
  *outPixels = pixels;
  return true;
}

/** Samples an RGB565 buffer at target image coordinates with bilinear scaling. */
static inline uint16_t sampleRgb565Scaled(const uint16_t* pixels,
                                          uint16_t srcW, uint16_t srcH,
                                          uint16_t dstW, uint16_t dstH,
                                          int16_t imgX, int16_t imgY) {
  if (dstW == srcW && dstH == srcH) {
    return pixels[static_cast<size_t>(imgY) * srcW + imgX];
  }
  const float sourceY = static_cast<float>(imgY) * (srcH - 1) / (dstH - 1);
  const uint16_t y0 = sourceY;
  const uint16_t y1 = y0 + 1 < srcH ? y0 + 1 : srcH - 1;
  const float fy = sourceY - y0;

  const float sourceX = static_cast<float>(imgX) * (srcW - 1) / (dstW - 1);
  const uint16_t x0 = sourceX;
  const uint16_t x1 = x0 + 1 < srcW ? x0 + 1 : srcW - 1;
  const float fx = sourceX - x0;

  const uint16_t* row0 = pixels + static_cast<size_t>(y0) * srcW;
  const uint16_t* row1 = (y1 == y0) ? row0 : (pixels + static_cast<size_t>(y1) * srcW);
  const uint16_t top = blendRGB565(row0[x0], row0[x1], fx);
  const uint16_t bottom = blendRGB565(row1[x0], row1[x1], fx);
  return blendRGB565(top, bottom, fy);
}

#if !defined(DSP_LCD) && !defined(DSP_OLED)
/** Draws a scaled RGB565 background bitmap row-by-row to the TFT display. */
static bool drawRgb565Scaled(const uint16_t* pixels, uint16_t srcW, uint16_t srcH,
                             int16_t left, int16_t top, uint16_t dstW, uint16_t dstH,
                             uint16_t* rowBuf, uint16_t maxRowBuf, const char* label) {
  if (!pixels || dstW > maxRowBuf || dstH > maxRowBuf) {
    Serial.printf("##[ERROR]#\t%s display is too large to scale\n", label);
    return false;
  }
  if (dstW == srcW && dstH == srcH) {
    for (uint16_t y = 0; y < dstH; ++y) {
      memcpy(rowBuf, pixels + static_cast<size_t>(y) * srcW, dstW * sizeof(uint16_t));
      dsp.drawRGBBitmap(left, top + y, rowBuf, dstW, 1);
    }
    return true;
  }
  for (uint16_t y = 0; y < dstH; ++y) {
    for (uint16_t x = 0; x < dstW; ++x) {
      rowBuf[x] = sampleRgb565Scaled(pixels, srcW, srcH, dstW, dstH, x, y);
    }
    dsp.drawRGBBitmap(left, top + y, rowBuf, dstW, 1);
  }
  return true;
}
#endif

// Расчёт тёплого оранжево-красного отблеска нити накала вокруг центрального колпачка
// Переменные двухступенчатого прогрева лампы:
// 1. Сначала раскаляется нить накала (0..2000 мс)
// 2. Затем плавно зажигается люминофор (2000..4200 мс)
// В прогреве VU-сигнал не влияет на радиус кольца: зелёное поле не пульсирует волнами.
static uint32_t eyeWarmupStartMs = 0;
static float eyeHeaterFactor = 1.0f;
static float eyePhosphorFactor = 1.0f;
static bool eyeWarmupActive = false;

// Переменные циклической смены стилей (Auto cycle) с плавным затуханием без повторного накала
static uint8_t  eyeCycleActiveStyle = 0;
static uint32_t eyeCycleLastSwitchMs = 0;
static uint32_t eyeMorphStartMs = 0;
static bool     eyeMorphActive = false;
static bool     eyeMorphSwitched = false;
static float    eyeMorphFactor = 1.0f;
static int8_t   eyeMorphTargetStyle = -1;

void trigger6E5CStyleMorph(uint8_t targetStyle) {
  if (targetStyle >= 3) {
    eyeMorphTargetStyle = -1;
    eyeCycleLastSwitchMs = millis();
    return;
  }
  if (eyeCycleActiveStyle == targetStyle && !eyeMorphActive) return;
  eyeMorphTargetStyle = static_cast<int8_t>(targetStyle);
  eyeMorphActive = true;
  eyeMorphSwitched = false;
  eyeMorphStartMs = millis();
}

static inline uint16_t cathodeGlowColor(float radial, int16_t dx, int16_t dy,
                                        int16_t innerGlow, int16_t outerGlow) {
  const float startR = innerGlow * 0.85f;
  const float spanR  = (outerGlow * 0.92f) - startR;
  if (spanR <= 1.0f || eyeHeaterFactor <= 0.001f) return 0x0000;

  const float normDist = constrain((radial - startR) / spanR, 0.0f, 1.0f);
  const float inv = 1.0f - normDist;
  const float falloff = inv * inv * inv;

  constexpr float bayer2x2[2][2] = {
    { 0.125f, 0.625f },
    { 0.875f, 0.375f }
  };
  const float dither = bayer2x2[dy & 1][dx & 1];

  // Чисто красный размытый туман с дизерингом Bayer 2x2 (без жёлтых точек в ореоле)
  const float rawRed = 5.5f * falloff * eyeHeaterFactor;
  const uint8_t red  = min<int>(31, static_cast<int>(rawRed + dither));

  // Тёплый оранжево-жёлтый отблеск строго у самого бортика колпачка (первые 4 пикселя)
  uint8_t green = 0;
  const float rimDist = radial - static_cast<float>(innerGlow);
  if (rimDist >= -1.0f && rimDist < 4.0f) {
    const float rimT = 1.0f - constrain(rimDist / 4.0f, 0.0f, 1.0f);
    green = static_cast<uint8_t>(2.0f * rimT * rimT * eyeHeaterFactor);
  }

  return (red << 11) | (green << 5);
}



// Возвращает активную форму лампы (0 = EM4, 1 = Крест EM1, 2 = Круг)
static inline uint8_t getEyeStyleMode() {
  const uint8_t cfgStyle = config.store.screensaver6E5CStyle;
  if (cfgStyle == 3 || eyeMorphActive) {
    return constrain(eyeCycleActiveStyle, static_cast<uint8_t>(0), static_cast<uint8_t>(2));
  }
  return constrain(cfgStyle, static_cast<uint8_t>(0), static_cast<uint8_t>(2));
}


struct EyeRenderParams {

  uint8_t style;
  float topCos, topSin;
  bool topOverlap;
  float botCos, botSin;
  bool botOverlap;
  float ringOuterRadius;
  float peakRimDepth;
};

static uint16_t eyeRingColor(const EyeRenderParams& p,
                             int16_t dx, int16_t dy,
                             int16_t innerGlow, int16_t outerGlow) {
  const float edgeFadePixels = (p.style == 0) ? 10.0f : 6.0f;
  const int32_t distanceSquared = static_cast<int32_t>(dx) * dx +
      static_cast<int32_t>(dy) * dy;
  const float radial = sqrtf(static_cast<float>(distanceSquared));

  const float innerEdge = radial - innerGlow;
  const float innerCov = constrain(innerEdge / edgeFadePixels, 0.0f, 1.0f);
  const float innerSmooth = innerCov * innerCov * (3.0f - 2.0f * innerCov);

  const float effectiveOuter = (p.style == 2)
      ? min(static_cast<float>(outerGlow), p.ringOuterRadius)
      : static_cast<float>(outerGlow);
  const float outerLimitEdge = effectiveOuter - radial;
  const float outerCov = constrain(outerLimitEdge / edgeFadePixels, 0.0f, 1.0f);
  const float outerSmooth = outerCov * outerCov * (3.0f - 2.0f * outerCov);
  const float radialSmooth = min(innerSmooth, outerSmooth);

  
   const uint16_t glowBg = cathodeGlowColor(radial, dx, dy, innerGlow, outerGlow);
  if (radialSmooth <= 0.001f) return glowBg;


  const float absDx = fabsf(static_cast<float>(dx));
  const float absDy = fabsf(static_cast<float>(dy));
  float sectorSmooth = 1.0f;
  float overlapFactor = 0.0f;
  float wireShadow = 1.0f;

  if (p.style == 0) {
    // --- СТИЛЬ 0: Два лепестка (ЕМ4) ---
    const bool isBottom = (dy > 0);
    const float gapCos = isBottom ? p.botCos : p.topCos;
    const float gapSin = isBottom ? p.botSin : p.topSin;
    const bool overlap = isBottom ? p.botOverlap : p.topOverlap;

    if (!overlap) {
      const float sectorEdge = absDx * gapCos - absDy * gapSin;
      const float sectorCoverage = constrain(sectorEdge / edgeFadePixels, 0.0f, 1.0f);
      sectorSmooth = sectorCoverage * sectorCoverage * (3.0f - 2.0f * sectorCoverage);
    } else {
      const float overlapEdge = absDy * gapSin - absDx * gapCos;
      if (overlapEdge > 0.0f) {
        const float cov = constrain(overlapEdge / 3.0f, 0.0f, 1.0f);
        overlapFactor = cov * cov * (3.0f - 2.0f * cov);
      }
    }
    if (absDx > absDy && absDy < 3.0f) {
      const float t = absDy / 3.0f;
      wireShadow = 0.58f + 0.42f * (t * t * (3.0f - 2.0f * t));
    }
  } else if (p.style == 1) {
    // --- СТИЛЬ 1: Четыре луча / Крест (EM1) ---
    const float u = max(absDx, absDy);
    const float v = min(absDx, absDy);
    if (!p.topOverlap) {
      const float sectorEdge = v * p.topCos - u * p.topSin;
      const float sectorCoverage = constrain(sectorEdge / edgeFadePixels, 0.0f, 1.0f);
      sectorSmooth = sectorCoverage * sectorCoverage * (3.0f - 2.0f * sectorCoverage);
    } else {
      const float overlapEdge = u * p.topSin - v * p.topCos;
      if (overlapEdge > -1.5f) {
        const float cov = constrain((overlapEdge + 1.5f) / 3.0f, 0.0f, 1.0f);
        overlapFactor = sqrtf(cov);
      }
    }
  } else {
    // --- СТИЛЬ 2: Концентрический круг с яркой жёлтой короной на пиках ---
    if (p.peakRimDepth > 0.0f) {
      const float distFromRim = static_cast<float>(outerGlow) - radial;
      if (distFromRim < p.peakRimDepth) {
        const float rimCov = constrain((p.peakRimDepth - distFromRim) / 4.0f, 0.0f, 1.0f);
        overlapFactor = sqrtf(rimCov);
      }
    }
  }

const float coverage = min(radialSmooth, sectorSmooth);
if (coverage <= 0.001f) return glowBg;

const float activeGlow = coverage * wireShadow * eyePhosphorFactor * eyeMorphFactor;

  constexpr float bayer2x2[2][2] = {
    { 0.125f, 0.625f },
    { 0.875f, 0.375f }
  };
  const float dither = bayer2x2[dy & 1][dx & 1];

  const float rawGreen = (36.0f + 27.0f * overlapFactor) * activeGlow;
  const uint8_t bgRed = (glowBg >> 11) & 0x1F;
  const float rawRed   = (2.0f + 24.0f * overlapFactor) * activeGlow + bgRed * (1.0f - activeGlow);
  const float rawBlue  = (2.0f + 4.0f * overlapFactor) * activeGlow;

  const uint8_t green = min(63, static_cast<int>(rawGreen + dither));
  const uint8_t red   = min(31, static_cast<int>(rawRed + dither));
  const uint8_t blue  = min(31, static_cast<int>(rawBlue + dither));
  return (red << 11) | (green << 5) | blue;
}




AnalogVuWidget::~AnalogVuWidget() {
  free(_backgroundPixels);
}

void AnalogVuWidget::init(uint16_t bgcolor) {
  Widget::init({0, 0, 1, WA_CENTER}, 0x8000, bgcolor);
  _assetReady = _assetLoaded = false;
  eyeWarmupStartMs = 0;
  eyeHeaterFactor = 0.0f;
  eyePhosphorFactor = 0.0f;
  free(_backgroundPixels);
  _backgroundPixels = nullptr;
#if DSP_MODEL == DSP_NV3007_142 || DSP_MODEL == DSP_ST7789_170
  _sourceWidth = 428;
  _sourceHeight = 142;
#else
  _sourceWidth = _sourceHeight = 240;
#endif
  _imageWidth = _imageHeight = 0;
  _imageLeft = _imageTop = 0;
  for (uint8_t channel = 0; channel < 2; ++channel) {
    _centerX[channel] = _centerY[channel] = 0;
    _needleX[channel] = _needleY[channel] = 0;
    _smoothedLevel[channel] = _drawnLevel[channel] = 0;
    _needleDrawn[channel] = false;
  }
  _peakMax = 1;
  _gain = 1;
  _eyeGapAngle = 33.0f * 0.01745329252f;
  _eyeDrawn = false;
  _lastUpdate = 0;
}

bool AnalogVuWidget::_loadBackground() {
  if (_assetLoaded) return _assetReady;
  _assetLoaded = true;
#if DSP_MODEL == DSP_NV3007_142 || DSP_MODEL == DSP_ST7789_170
  const char* path = "/vu_meter_stereo_428x142.rgb565";
#else
  const char* path = "/vu_meter_round_240.rgb565";
#endif
  _assetReady = loadRgb565Asset(path, _sourceWidth, _sourceHeight, &_backgroundPixels, "Analog VU");
  return _assetReady;
}

bool AnalogVuWidget::_drawBackground() {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
  if (!_assetReady) return false;
  const bool ok = drawRgb565Scaled(_backgroundPixels, _sourceWidth, _sourceHeight,
                                   _imageLeft, _imageTop, _imageWidth, _imageHeight,
                                   _eyeRow, sizeof(_eyeRow) / sizeof(_eyeRow[0]), "Analog VU");
  if (!ok) _assetReady = false;
  return ok;
#else
  return false;
#endif
}

bool AnalogVuWidget::_restoreNeedle(uint8_t channel) {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
#if DSP_MODEL == DSP_NV3007_142 || DSP_MODEL == DSP_ST7789_170
  constexpr uint16_t maxSourceWidth = 428;
#else
  constexpr uint16_t maxSourceWidth = 240;
#endif
  constexpr uint16_t maxNeedleWidth = 14;
  uint16_t sourceRow0[maxSourceWidth], sourceRow1[maxSourceWidth];
  uint16_t pixels[maxNeedleWidth];
  const bool stereo =
#if DSP_MODEL == DSP_NV3007_142 || DSP_MODEL == DSP_ST7789_170
    true;
#else
    false;
#endif
  const uint16_t widthScale = stereo ? 428 : 240;
  const uint16_t scaledWidth = 11 * _imageWidth / widthScale;
  const uint16_t minimumWidth = 11;
  const uint16_t needleWidth = scaledWidth < minimumWidth ? minimumWidth : scaledWidth;

  if (needleWidth > maxNeedleWidth) return false;

  const int16_t deltaX = _needleX[channel] - _centerX[channel];
  const int16_t deltaY = _needleY[channel] - _centerY[channel];
  if (deltaY == 0) return true;

  const int16_t direction = deltaY < 0 ? -1 : 1;
  const float len = hypotf(static_cast<float>(deltaX), static_cast<float>(deltaY));
  const int16_t baseOffset = stereo ? (32 * _imageWidth / widthScale) : 1;
  const int16_t baseY = len > 0.0f
      ? (_centerY[channel] + lroundf(deltaY * baseOffset / len))
      : (_centerY[channel] + direction);

  const int16_t firstY = baseY - direction * 3;
  const int16_t lastY = _needleY[channel] + direction * 3;

  for (int16_t y = firstY; direction < 0 ? y >= lastY : y <= lastY; y += direction) {
    const float position = static_cast<float>(y - _centerY[channel]) / deltaY;
    const int16_t centerX = _centerX[channel] + lroundf(deltaX * position);
    const int16_t screenX = centerX - needleWidth / 2;
    const int16_t imageX = screenX - _imageLeft;
    const int16_t imageY = y - _imageTop;
    if (imageX < 0 || imageX + needleWidth > _imageWidth || imageY < 0 || imageY >= _imageHeight) continue;

    const float sourceY = static_cast<float>(imageY) * (_sourceHeight - 1) / (_imageHeight - 1);
    const uint16_t y0 = sourceY;
    const uint16_t y1 = y0 + 1 < _sourceHeight ? y0 + 1 : _sourceHeight - 1;
    const float fy = sourceY - y0;
    memcpy(sourceRow0, _backgroundPixels + y0 * _sourceWidth, _sourceWidth * sizeof(uint16_t));
    if (y1 == y0) memcpy(sourceRow1, sourceRow0, _sourceWidth * sizeof(uint16_t));
    else memcpy(sourceRow1, _backgroundPixels + y1 * _sourceWidth, _sourceWidth * sizeof(uint16_t));

    for (uint16_t i = 0; i < needleWidth; ++i) {
      const float sourceX = static_cast<float>(imageX + i) * (_sourceWidth - 1) / (_imageWidth - 1);
      const uint16_t x0 = sourceX;
      const uint16_t x1 = x0 + 1 < _sourceWidth ? x0 + 1 : _sourceWidth - 1;
      const float fx = sourceX - x0;
      const uint16_t top = blendRGB565(sourceRow0[x0], sourceRow0[x1], fx);
      const uint16_t bottom = blendRGB565(sourceRow1[x0], sourceRow1[x1], fx);
      pixels[i] = blendRGB565(top, bottom, fy);
    }
    dsp.drawRGBBitmap(screenX, y, pixels, needleWidth, 1);
  }
  return true;
#else
  return false;
#endif
}




void AnalogVuWidget::_drawNeedle(uint8_t channel, float level) {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
  constexpr float pi = 3.14159265f;
  if (!_backgroundPixels) return;

  const bool stereo =
#if DSP_MODEL == DSP_NV3007_142 || DSP_MODEL == DSP_ST7789_170
    true;
#else
    false;
#endif

  const uint16_t widthScale = stereo ? 428 : 240;
  const float scale = static_cast<float>(_imageWidth) / static_cast<float>(widthScale);
  const float needleLen  = (stereo ? 112.0f : 140.0f) * scale;
  const float baseOffset = (stereo ? 32.0f  : 5.0f)   * scale;
  const float baseHalfW  = (stereo ? 1.35f  : 1.85f)  * scale;
  const float tipHalfW   = (stereo ? 0.55f  : 0.85f)  * scale;
  const float pad = baseHalfW + 2.0f;

  const float cx = static_cast<float>(_centerX[channel]);
  const float cy = static_cast<float>(_centerY[channel]);

  const int16_t maxImgX = _imageLeft + static_cast<int16_t>(_imageWidth) - 1;
  const int16_t maxImgY = _imageTop + static_cast<int16_t>(_imageHeight) - 1;

  auto calcBounds = [&](float lvl, int16_t& bx0, int16_t& by0, int16_t& bx1, int16_t& by1) {
    const float ang = (stereo ? (-130.5f + lvl * 81.0f) : (-131.0f + lvl * 82.0f)) * pi / 180.0f;
    const float ux = cosf(ang);
    const float uy = sinf(ang);
    const float bX = cx + ux * baseOffset;
    const float bY = cy + uy * baseOffset;
    const float tX = cx + ux * needleLen;
    const float tY = cy + uy * needleLen;
    bx0 = constrain(static_cast<int16_t>(floorf(min(bX, tX) - pad)), _imageLeft, maxImgX);
    bx1 = constrain(static_cast<int16_t>(ceilf(max(bX, tX) + pad)), _imageLeft, maxImgX);
    by0 = constrain(static_cast<int16_t>(floorf(min(bY, tY) - pad)), _imageTop, maxImgY);
    by1 = constrain(static_cast<int16_t>(ceilf(max(bY, tY) + pad)), _imageTop, maxImgY);
  };

  int16_t x0, y0, x1, y1;
  calcBounds(level, x0, y0, x1, y1);

  if (_needleDrawn[channel]) {
    int16_t ox0, oy0, ox1, oy1;
    calcBounds(_drawnLevel[channel], ox0, oy0, ox1, oy1);
    x0 = min(x0, ox0);
    y0 = min(y0, oy0);
    x1 = max(x1, ox1);
    y1 = max(y1, oy1);
  }

  const int16_t rectW = x1 - x0 + 1;
  const int16_t rectH = y1 - y0 + 1;
  if (rectW <= 0 || rectH <= 0) return;

  // Многоразовый буфер под область обновления для мгновенной пакетной отправки по SPI
  static uint16_t* patchBuf = nullptr;
  static size_t patchCap = 0;
  const size_t neededPixels = static_cast<size_t>(rectW) * rectH;
  if (neededPixels > patchCap) {
    const size_t bytes = neededPixels * sizeof(uint16_t);
    uint16_t* newBuf = static_cast<uint16_t*>(psramInit() ? ps_realloc(patchBuf, bytes) : realloc(patchBuf, bytes));
    if (!newBuf) newBuf = static_cast<uint16_t*>(realloc(patchBuf, bytes));
    if (!newBuf) return;
    patchBuf = newBuf;
    patchCap = neededPixels;
  }

  const float angle = (stereo ? (-130.5f + level * 81.0f) : (-131.0f + level * 82.0f)) * pi / 180.0f;
  const float ux = cosf(angle);
  const float uy = sinf(angle);
  const float nx = -uy;
  const float ny = ux;

  _needleX[channel] = lroundf(cx + ux * needleLen);
  _needleY[channel] = lroundf(cy + uy * needleLen);
  uint16_t needleColor;
  if (stereo) {
    // Цвет стрелки для прямоугольного экрана NV3007 (и ST7789)
    needleColor = 0xA000; 
  } else {
    // Цвет стрелки для круглого экрана (GC9A01A)
    needleColor = 0x8800; 
  }

  //const uint16_t needleColor = stereo ? 0xA000 : 0x8800;
  const float spanLen = max(1.0f, needleLen - baseOffset);

  // Формируем весь прямоугольник в памяти без обращения к шине дисплея
  size_t idx = 0;
  for (int16_t y = y0; y <= y1; ++y) {
    const float py = static_cast<float>(y) - cy;
    for (int16_t x = x0; x <= x1; ++x) {
      uint16_t color = sampleRgb565Scaled(_backgroundPixels, _sourceWidth, _sourceHeight,
                                          _imageWidth, _imageHeight,
                                          x - _imageLeft, y - _imageTop);

      const float px = static_cast<float>(x) - cx;
      const float s = px * ux + py * uy;
      if (s >= baseOffset - 1.0f && s <= needleLen + 1.0f) {
        const float t = constrain((s - baseOffset) / spanLen, 0.0f, 1.0f);
        const float halfW = baseHalfW + (tipHalfW - baseHalfW) * t;
        const float d = fabsf(px * nx + py * ny);
        if (d <= halfW + 1.0f) {
          const float edgePerp = halfW + 0.5f - d;
          const float edgeTip  = needleLen + 0.5f - s;
          const float edgeBase = s - baseOffset + 0.5f;
          const float alpha = constrain(min(edgePerp, min(edgeTip, edgeBase)), 0.0f, 1.0f);
          if (alpha > 0.01f) {
            color = blendRGB565(color, needleColor, alpha);
          }
        }
      }
      patchBuf[idx++] = color;
    }
  }

  // Отправляем весь прямоугольник на экран ОДНИМ пакетом (без мерцания и разрывов)
  dsp.drawRGBBitmap(x0, y0, patchBuf, rectW, rectH);

  _drawnLevel[channel] = level;
  _needleDrawn[channel] = true;
#endif
}






void AnalogVuWidget::_draw6E5C(float level, bool redrawBackground) {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
  const uint16_t screenWidth = dsp.width();
  const uint16_t screenHeight = dsp.height();
  if (screenWidth < 2 || screenHeight < 2 || screenWidth > 512 || screenHeight > 512) {
    Serial.println("##[ERROR]#\t6E5C display is too large to draw");
    return;
  }

const uint8_t eyeStyleMode = getEyeStyleMode();
static uint8_t prevDrawnEyeStyle = 255;
const bool styleChanged = (prevDrawnEyeStyle != eyeStyleMode);
prevDrawnEyeStyle = eyeStyleMode;


  const int16_t centerX = screenWidth / 2;
  const int16_t centerY = screenHeight / 2;
  const int16_t radius = min(screenWidth, screenHeight) / 2 - 4;
  if (radius < 20) return;

  const float normalizedLevel = max(0.0f, level);
  constexpr float pi = 3.14159265f;

  // Большой колпачок (34%) и широкий внешний край (86%) для всех стилей
  const int16_t innerGlow = radius * 36 / 100;
  const int16_t outerGlow = radius * 86 / 100;
  const int16_t hubRadius = radius * 34 / 100;
  const int16_t rimRadius = radius - 3;

  EyeRenderParams params{};
  params.style = eyeStyleMode;


  if (params.style == 0) {
    // Два лепестка (ЕМ4): при отсутствии сигнала зелёный сектор в 2 раза уже (42° вместо 84°),
    // при полном сигнале верхний лепесток так же полностью смыкается
    const float topGapAngle = (69.0f - 69.0f * (normalizedLevel * 0.92f)) * pi / 180.0f;
    params.topOverlap = topGapAngle < 0.0f;
    params.topCos = cosf(fabsf(topGapAngle));
    params.topSin = sinf(fabsf(topGapAngle));

    const float botGapAngle = (69.0f - 69.0f * (powf(normalizedLevel, 1.35f) * 0.58f)) * pi / 180.0f;
    params.botOverlap = botGapAngle < 0.0f;
    params.botCos = cosf(fabsf(botGapAngle));
    params.botSin = sinf(fabsf(botGapAngle));
  }
 else if (params.style == 1) {
    // Четыре луча / Крест (EM1): множитель 0.88f даёт периодическое смыкание и салатовый нахлёст на пиках
    const float crossAngle = (42.0f - 42.0f * (normalizedLevel * 0.94f)) * pi / 180.0f;
    params.topOverlap = crossAngle < 0.0f;
    params.topCos = cosf(fabsf(crossAngle));
    params.topSin = sinf(fabsf(crossAngle));


  } else {
    // В тишине и после прогрева вокруг колпачка мягко проявляется тонкое изумрудное кольцо (+10 px),
    // а на пиках (> 1.01f) по краю вспыхивает аккуратная 20-пиксельная жёлто-салатовая кайма
    const float minRingRadius = static_cast<float>(innerGlow + 10);
    const float maxRingRadius = static_cast<float>(outerGlow);
    params.ringOuterRadius = minRingRadius + (maxRingRadius - minRingRadius) * min(1.0f, normalizedLevel);
    params.peakRimDepth = normalizedLevel > 1.01f
        ? min(20.0f, (normalizedLevel - 1.01f) * 35.0f)
        : 0.0f;
  }




  static float prevOuterRadius = 0.0f;
  static float prevPeakDepth = 0.0f;

  const int32_t radiusSquared = static_cast<int32_t>(radius) * radius;
  const int32_t innerGlowSquared = static_cast<int32_t>(innerGlow) * innerGlow;
  const int32_t outerGlowSquared = static_cast<int32_t>(outerGlow) * outerGlow;
  const int32_t hubRadiusSquared = static_cast<int32_t>(hubRadius) * hubRadius;
  const int32_t rimRadiusSquared = static_cast<int32_t>(rimRadius) * rimRadius;

  const bool drawBackground = redrawBackground || !_eyeDrawn;
  if (drawBackground) {
    dsp.fillRect(0, 0, screenWidth, screenHeight, 0x0000);
    for (int16_t y = centerY - radius; y <= centerY + radius; ++y) {
      const int16_t dy = y - centerY;
      const int32_t rowRemaining = radiusSquared - static_cast<int32_t>(dy) * dy;
      const int16_t halfWidth = static_cast<int16_t>(sqrtf(static_cast<float>(rowRemaining)));
      const int16_t left = centerX - halfWidth;
      const int16_t right = centerX + halfWidth;
      const uint16_t rowWidth = right - left + 1;

      for (int16_t x = left; x <= right; ++x) {
        const int16_t dx = x - centerX;
        const int32_t distanceSquared = static_cast<int32_t>(dx) * dx +
            static_cast<int32_t>(dy) * dy;
        const int16_t distance = static_cast<int16_t>(sqrtf(static_cast<float>(distanceSquared)));
       uint16_t color = cathodeGlowColor(static_cast<float>(distance), dx, dy, innerGlow, outerGlow);


        if (distanceSquared >= rimRadiusSquared) {
          color = 0x4208;
        } else if (distanceSquared >= innerGlowSquared &&
                   distanceSquared <= outerGlowSquared) {
          color = eyeRingColor(params, dx, dy, innerGlow, outerGlow);
        }

        if (distanceSquared <= hubRadiusSquared) {
          color = 0x0000;
          if (dx < -hubRadius / 3 && dy < -hubRadius / 3 &&
              distance < hubRadius - 5) {
            color = 0x2104;
          }
          const int16_t dotRadius = max<int16_t>(3, hubRadius / 4);
          if (distance <= dotRadius) {
            const float t = 1.0f - static_cast<float>(distance) / (dotRadius + 1);
            const uint8_t red = static_cast<uint8_t>(30.0f * t * t * eyeHeaterFactor);
            const uint8_t green = static_cast<uint8_t>(6.0f * t * t * eyeHeaterFactor);
            color = (red << 11) | (green << 5);
          }
        }

        _eyeRow[x - left] = color;
      }
      dsp.drawRGBBitmap(left, y, _eyeRow, rowWidth, 1);
    }
  } else {
    // 1. Во время прогрева плавно разжигаем огонёк накала в центре колпачка
    if (eyeWarmupActive) {
      for (int16_t y = centerY - hubRadius; y <= centerY + hubRadius; ++y) {
        const int16_t dy = y - centerY;
        const int16_t halfW = static_cast<int16_t>(sqrtf(static_cast<float>(hubRadiusSquared - dy * dy)));
        for (int16_t x = centerX - halfW; x <= centerX + halfW; ++x) {
          const int16_t dx = x - centerX;
          const int16_t dist = static_cast<int16_t>(sqrtf(static_cast<float>(dx * dx + dy * dy)));
          uint16_t c = 0x0000;
          if (dx < -hubRadius / 3 && dy < -hubRadius / 3 && dist < hubRadius - 5) {
            c = 0x2104;
          }
          const int16_t dotRadius = max<int16_t>(3, hubRadius / 4);
          if (dist <= dotRadius) {
            const float t = 1.0f - static_cast<float>(dist) / (dotRadius + 1);
            const uint8_t red = static_cast<uint8_t>(30.0f * t * t * eyeHeaterFactor);
            const uint8_t green = static_cast<uint8_t>(6.0f * t * t * eyeHeaterFactor);
            c = (red << 11) | (green << 5);
          }
          _eyeRow[x - (centerX - halfW)] = c;
        }
        dsp.drawRGBBitmap(centerX - halfW, y, _eyeRow, halfW * 2 + 1, 1);
      }
    }

    // 2. Границы обновления кольца: для круга (style == 2) — быстрая дельта-отрисовка,
    // но во время прогрева и смены стиля обновляем всё рабочее кольцо целиком!
    int16_t dirtyInner = innerGlow;
    int16_t dirtyOuter = outerGlow;
  if (params.style == 2 && !eyeWarmupActive && !eyeMorphActive && !styleChanged) {

      float dirtyInnerF = min(prevOuterRadius, params.ringOuterRadius) - 10.0f;
      float dirtyOuterF = max(prevOuterRadius, params.ringOuterRadius) + 10.0f;

      const float maxPeak = max(prevPeakDepth, params.peakRimDepth);
      if (maxPeak > 0.0f) {
        dirtyInnerF = min(dirtyInnerF, static_cast<float>(outerGlow) - maxPeak - 8.0f);
        dirtyOuterF = static_cast<float>(outerGlow);
      }
      dirtyInner = max<int16_t>(innerGlow, static_cast<int16_t>(floorf(dirtyInnerF)));
      dirtyOuter = min<int16_t>(outerGlow, static_cast<int16_t>(ceilf(dirtyOuterF)));
    }

    if (dirtyOuter >= dirtyInner) {
      const int32_t dInSq = static_cast<int32_t>(dirtyInner) * dirtyInner;
      const int32_t dOutSq = static_cast<int32_t>(dirtyOuter) * dirtyOuter;

      for (int16_t y = centerY - dirtyOuter; y <= centerY + dirtyOuter; ++y) {
        const int16_t dy = y - centerY;
        const int32_t dySq = static_cast<int32_t>(dy) * dy;
        const int16_t outerHalf = static_cast<int16_t>(sqrtf(static_cast<float>(dOutSq - dySq)));
        const int16_t innerHalf = dySq < dInSq
            ? static_cast<int16_t>(sqrtf(static_cast<float>(dInSq - dySq)))
            : 0;

        if (innerHalf > 0) {
          const uint16_t wingWidth = outerHalf - innerHalf + 1;
          for (uint16_t i = 0; i < wingWidth; ++i) {
            const int16_t dx = -outerHalf + i;
            _eyeRow[i] = eyeRingColor(params, dx, dy, innerGlow, outerGlow);
          }
          dsp.drawRGBBitmap(centerX - outerHalf, y, _eyeRow, wingWidth, 1);

          for (uint16_t i = 0; i < wingWidth; ++i) {
            const int16_t dx = innerHalf + i;
            _eyeRow[i] = eyeRingColor(params, dx, dy, innerGlow, outerGlow);
          }
          dsp.drawRGBBitmap(centerX + innerHalf, y, _eyeRow, wingWidth, 1);
        } else {
          const uint16_t fullWidth = outerHalf * 2 + 1;
          for (uint16_t i = 0; i < fullWidth; ++i) {
            const int16_t dx = -outerHalf + i;
            _eyeRow[i] = eyeRingColor(params, dx, dy, innerGlow, outerGlow);
          }
          dsp.drawRGBBitmap(centerX - outerHalf, y, _eyeRow, fullWidth, 1);
        }
      }
    }
  }

  prevOuterRadius = params.ringOuterRadius;
  prevPeakDepth = params.peakRimDepth;
  _eyeDrawn = true;
  _eyeGapAngle = params.ringOuterRadius;
    _drawnLevel[0] = normalizedLevel;
  _needleDrawn[0] = _needleDrawn[1] = false;

  _lastUpdate = millis();
#endif
}








#if defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
  extern void fadeOutFor6E5C();
  extern volatile bool eyeReadyToDraw;
  extern void startEyeTransition();
  extern void confirmEyeDrawn();
#endif
static bool eyeWaitingForFadeOut = false;

void AnalogVuWidget::_draw() {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
  if (!_active) {
    eyeWaitingForFadeOut = false;
    return;
  }
  if (config.store.screensaverPlaying6E5C) {
    eyeWarmupStartMs = millis();
    eyeWarmupActive = true;
    eyeHeaterFactor = 0.0f;
    eyePhosphorFactor = 0.0f;
    eyeCycleActiveStyle = (config.store.screensaver6E5CStyle < 3) ? config.store.screensaver6E5CStyle : 0;
    eyeMorphTargetStyle = -1;
    eyeCycleLastSwitchMs = millis();
    eyeMorphActive = false;
    eyeMorphSwitched = false;
    eyeMorphFactor = 1.0f;
    _smoothedLevel[0] = 0.0f;
    _smoothedLevel[1] = 0.0f;
    _drawnLevel[0] = 0.0f;
    _draw6E5C(_smoothedLevel[0], true);


  #if defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
    confirmEyeDrawn();
  #endif
    return;
  }

  eyeWaitingForFadeOut = false;

  dsp.fillRect(0, 0, dsp.width(), dsp.height(), _bgcolor);

  if (!_loadBackground()) return;

#if DSP_MODEL == DSP_NV3007_142 || DSP_MODEL == DSP_ST7789_170
  _imageWidth = min(static_cast<uint16_t>(dsp.width()),
                    static_cast<uint16_t>(static_cast<uint32_t>(dsp.height()) * _sourceWidth / _sourceHeight));
  _imageHeight = _imageWidth * _sourceHeight / _sourceWidth;
  if (_imageWidth < 2 || _imageHeight < 2) return;
  _imageLeft = (static_cast<int16_t>(dsp.width()) - _imageWidth) / 2;
  _imageTop = (static_cast<int16_t>(dsp.height()) - _imageHeight) / 2;
    _centerX[0] = _imageLeft + 110 * _imageWidth / _sourceWidth;
  _centerX[1] = _imageLeft + 315 * _imageWidth / _sourceWidth;
  _centerY[0] = _centerY[1] = _imageTop + 140 * _imageHeight / _sourceHeight;

#else

  _imageWidth = _imageHeight = min(dsp.width(), dsp.height());
  if (_imageWidth < 2) return;
  _imageLeft = (static_cast<int16_t>(dsp.width()) - _imageWidth) / 2;
  _imageTop = (static_cast<int16_t>(dsp.height()) - _imageHeight) / 2;
  _centerX[0] = _centerX[1] = _imageLeft + 120 * _imageWidth / 240;
  _centerY[0] = _centerY[1] = _imageTop + 195 * _imageHeight / 240;
#endif
  _needleDrawn[0] = _needleDrawn[1] = false;
  if (!_drawBackground()) return;
  _drawNeedle(0, _smoothedLevel[0]);
#if DSP_MODEL == DSP_NV3007_142 || DSP_MODEL == DSP_ST7789_170
  _drawNeedle(1, _smoothedLevel[1]);
#endif
#if defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
  confirmEyeDrawn();
#endif
#endif
}



void AnalogVuWidget::loop() {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
  const bool eyeMode = config.store.screensaverPlaying6E5C;
  const uint8_t eyeStyleMode = getEyeStyleMode();
const uint8_t vuAgcPreset = getVuAgcPreset();

  if (!_active || (!_assetReady && !eyeMode)) {
    eyeWaitingForFadeOut = false;
    return;
  }

  const uint8_t updateInterval = eyeMode
    ? ((eyeStyleMode == 2 || eyeMorphActive) ? 16 : 30)
    : 16;


  const uint32_t now = millis();
  if (now - _lastUpdate < updateInterval) return;
  const uint32_t elapsed = now - _lastUpdate;
  _lastUpdate = now;

  if (eyeMode) {
    if (eyeWarmupStartMs == 0) {
      eyeWarmupStartMs = now;
      eyeHeaterFactor = 0.0f;
      eyePhosphorFactor = 0.0f;
    }

    const uint32_t warmElapsed = now - eyeWarmupStartMs;
    // 1. Нить накала раскаляется за первые 2.2 секунды
    float heater = constrain(static_cast<float>(warmElapsed) / 2200.0f, 0.0f, 1.0f);
    heater = heater * heater * (3.0f - 2.0f * heater);

    // 2. С 3500 мс сверхплавное проявление (гамма 3.2 + дизеринг) за 4000 мс (до 7500 мс)
    float phosphor = 0.0f;
    if (warmElapsed > 3500) {
      const float rawP = constrain(static_cast<float>(warmElapsed - 3500) / 4000.0f, 0.0f, 1.0f);
      phosphor = powf(rawP, 3.2f);
    }

    eyeHeaterFactor = heater;
    eyePhosphorFactor = phosphor;
    eyeWarmupActive = warmElapsed < 7500;

    // Автоматический запуск смены стилей по таймеру при screensaver6E5CStyle == 3
    if (config.store.screensaver6E5CStyle == 3 && !eyeWarmupActive) {
      const uint32_t cycleIntervalMs = static_cast<uint32_t>(
          constrain(config.store.screensaver6E5CCycleMin, static_cast<uint8_t>(1), static_cast<uint8_t>(60))) * 60000UL;
      static uint8_t prevCycleMin = 0;
      if (prevCycleMin != config.store.screensaver6E5CCycleMin) {
        prevCycleMin = config.store.screensaver6E5CCycleMin;
        eyeCycleLastSwitchMs = now;
      }

      if (!eyeMorphActive && (now - eyeCycleLastSwitchMs >= cycleIntervalMs)) {
        eyeMorphTargetStyle = -1;
        eyeMorphActive = true;
        eyeMorphSwitched = false;
        eyeMorphStartMs = now;
      }
    } else {
      if (eyeWarmupActive) {
        eyeMorphActive = false;
        eyeCycleLastSwitchMs = now;
      }
    }

    // Отработка попиксельного морфинга (и для автоцикла, и для ручной смены стиля)
if (eyeMorphActive && !eyeWarmupActive) {
  constexpr uint32_t fadeOutMs  = 1000; // 1.0 сек плавное угасание
  constexpr uint32_t darkHoldMs = 250;  // 0.25 сек пауза в приглушённом баллоне
  constexpr uint32_t fadeInMs   = 1100; // 1.1 сек плавный розжиг
  const uint32_t mElapsed = now - eyeMorphStartMs;

  if (mElapsed < fadeOutMs) {
    const float t = 1.0f - static_cast<float>(mElapsed) / static_cast<float>(fadeOutMs);
    eyeMorphFactor = t * t * (3.0f - 2.0f * t);
  } else if (mElapsed < fadeOutMs + darkHoldMs) {
    eyeMorphFactor = 0.0f;
    if (!eyeMorphSwitched) {
      if (eyeMorphTargetStyle >= 0 && eyeMorphTargetStyle < 3) {
        eyeCycleActiveStyle = static_cast<uint8_t>(eyeMorphTargetStyle);
        eyeMorphTargetStyle = -1;
      } else {
        eyeCycleActiveStyle = (eyeCycleActiveStyle + 1) % 3;
      }
      eyeMorphSwitched = true;
    }
  } else if (mElapsed < fadeOutMs + darkHoldMs + fadeInMs) {
    const float t = static_cast<float>(mElapsed - fadeOutMs - darkHoldMs) / static_cast<float>(fadeInMs);
    eyeMorphFactor = t * t * (3.0f - 2.0f * t);
  } else {
    eyeMorphFactor = 1.0f;
    eyeMorphActive = false;
    eyeCycleLastSwitchMs = now;
  }
  #if defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
    extern void setEyeMorphBacklight(float morphLevel);
    setEyeMorphBacklight(eyeMorphFactor);
  #endif
} else {
  eyeMorphFactor = 1.0f;
}

}

#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  const uint16_t level = config.bluetoothActive ? btBridge.vuLevel : player.getVUlevel();
#else
  const uint16_t level = player.getVUlevel();
#endif




  const uint8_t left = (level >> 8) & 0xFF;
  const uint8_t right = level & 0xFF;
  const float rawLevel = max(left, right);


  // =========================================================================
  // АРУ С ПРЕСЕТАМИ (vuAgcPreset: 1 = Джаз/Классика, 2 = Универсальный, 3 = Электроника)
  // =========================================================================
  float adaptiveDivisor = 140.0f;
  float eyeCurve = 1.50f;
  const float sensScale = getVuSensitivityScale();

  if (eyeMode) {
    // Откалиброванное АРУ для лампы с учётом ручной чувствительности
    const float baseDecay      = (vuAgcPreset == 1) ? 0.07f : (vuAgcPreset == 3 ? 0.20f : 0.12f);
    const float baseAttack     = (vuAgcPreset == 1) ? 0.05f : (vuAgcPreset == 3 ? 0.10f : 0.07f);
    const float baseHeadroom   = (vuAgcPreset == 1) ? 0.80f : (vuAgcPreset == 3 ? 0.88f : 0.84f);

    const float agcDecayRate   = (eyeStyleMode == 2) ? (baseDecay + 0.02f) : baseDecay;
    const float agcAttackRate  = (eyeStyleMode == 2) ? (baseAttack + 0.01f) : baseAttack;
    const float targetHeadroom = (eyeStyleMode == 1) ? min(0.98f, baseHeadroom + 0.12f)
                               : (eyeStyleMode == 2) ? min(0.96f, baseHeadroom + 0.03f)
                               : baseHeadroom;
    eyeCurve                   = (eyeStyleMode == 2) ? 1.60f : 1.50f;

    static float eyeAgcPeak = 140.0f;
    if (rawLevel > 12.0f) {
      if (rawLevel > eyeAgcPeak) {
        eyeAgcPeak += (rawLevel - eyeAgcPeak) * agcAttackRate;
      } else {
        eyeAgcPeak = max(95.0f, eyeAgcPeak - agcDecayRate);
      }
    }
    adaptiveDivisor = max(60.0f, (eyeAgcPeak * targetHeadroom) / sensScale);
  } else {
    // Пресеты АРУ для стрелочного VU-метра с учётом ручной чувствительности:
    const float needlePeakDecay = (vuAgcPreset == 1) ? 0.12f : (vuAgcPreset == 3 ? 0.45f : 0.25f);
    const float needleTargetTop = ((vuAgcPreset == 1) ? 215.0f : (vuAgcPreset == 3 ? 250.0f : 235.0f)) * sensScale;
    const float needleGainSpeed = (vuAgcPreset == 1) ? 0.04f : (vuAgcPreset == 3 ? 0.14f : 0.08f);

    if (rawLevel > _peakMax) _peakMax = rawLevel;
    else _peakMax = max(1.0f, _peakMax - needlePeakDecay);

    const float targetGain = constrain(needleTargetTop / (_peakMax + 1.0f), 0.35f, 5.0f);
    _gain += (targetGain - _gain) * needleGainSpeed;
  }


  const float fadeSpeed = config.store.screensaverVufadespeed > 0
    ? config.store.screensaverVufadespeed
    : 8;

const float releaseSmoothing = eyeMode
  ? constrain(0.02f + fadeSpeed * 0.015f, 0.03f, 0.35f)
  : constrain(fadeSpeed * 0.018f, 0.03f, 0.36f);

  const float attackSmoothing = eyeMode ? (eyeStyleMode == 2 ? 0.24f : 0.45f) : 0.14f;

    const float needleUpdateThreshold = 0.0025f;


#if DSP_MODEL == DSP_NV3007_142 || DSP_MODEL == DSP_ST7789_170
  const float targetLevels[2] = {
    eyeMode ? ((eyeWarmupActive || eyeMorphActive) ? 0.0f : (left <= 3 ? 0.0f : powf(max(0.0f, left / adaptiveDivisor), eyeCurve)))
            : min(1.0f, left * _gain / 255.0f),
    eyeMode ? ((eyeWarmupActive || eyeMorphActive) ? 0.0f : (right <= 3 ? 0.0f : powf(max(0.0f, right / adaptiveDivisor), eyeCurve)))
            : min(1.0f, right * _gain / 255.0f)
  };

  for (uint8_t channel = 0; channel < 2; ++channel) {
    if (targetLevels[channel] >= _smoothedLevel[channel]) {
      _smoothedLevel[channel] += (targetLevels[channel] - _smoothedLevel[channel]) * attackSmoothing;
    } else {
      _smoothedLevel[channel] += (targetLevels[channel] - _smoothedLevel[channel]) * releaseSmoothing;
    }

    if (eyeMode) {
      const float dtScale = constrain(elapsed / 30.0f, 0.5f, 2.0f);
      const float speedRatio = fadeSpeed / 8.0f;
      const float maxRise = 0.040f * dtScale;
      const float maxFall = 0.012f * speedRatio * dtScale;
      const float delta = targetLevels[channel] - _smoothedLevel[channel];
      if (delta > maxRise) _smoothedLevel[channel] += maxRise;
      else if (delta < -maxFall) _smoothedLevel[channel] -= maxFall;
      else _smoothedLevel[channel] = targetLevels[channel];
    }
  }

  if (eyeMode) {
    const float eyeLevel = max(_smoothedLevel[0], _smoothedLevel[1]);
    if (eyeWarmupActive || eyeMorphActive) {
      _draw6E5C(eyeLevel, false);
    } else if (fabsf(eyeLevel - _drawnLevel[0]) >= needleUpdateThreshold) {
      _draw6E5C(eyeLevel);
    }
  } else {

    for (uint8_t channel = 0; channel < 2; ++channel) {
      if (fabsf(_smoothedLevel[channel] - _drawnLevel[channel]) >= needleUpdateThreshold) {
        _drawNeedle(channel, _smoothedLevel[channel]);
      }
    }
  }
#else
  const float targetLevel = eyeMode
    ? ((eyeWarmupActive || eyeMorphActive) ? 0.0f : (rawLevel <= 3.0f ? 0.0f : powf(max(0.0f, rawLevel / adaptiveDivisor), eyeCurve)))
    : min(1.0f, rawLevel * _gain / 255.0f);

  if (targetLevel >= _smoothedLevel[0]) {
    _smoothedLevel[0] += (targetLevel - _smoothedLevel[0]) * attackSmoothing;
  } else {
    _smoothedLevel[0] += (targetLevel - _smoothedLevel[0]) * releaseSmoothing;
  }

  if (eyeMode) {
    const float dtScale = constrain(elapsed / (eyeStyleMode == 2 ? 16.0f : 30.0f), 0.5f, 2.0f);
    const float speedRatio = fadeSpeed / 8.0f;
    const float maxRise = (eyeStyleMode == 2 ? 0.045f : 0.065f) * dtScale;
    const float maxFall = (eyeStyleMode == 2 ? 0.015f : 0.024f) * speedRatio * dtScale;
    const float delta = targetLevel - _smoothedLevel[0];
    if (delta > maxRise) _smoothedLevel[0] += maxRise;
    else if (delta < -maxFall) _smoothedLevel[0] -= maxFall;
    else _smoothedLevel[0] = targetLevel;
  }

  if (fabsf(_smoothedLevel[0] - _drawnLevel[0]) >= needleUpdateThreshold || (eyeMode && (eyeWarmupActive || eyeMorphActive))) {
    if (eyeMode) _draw6E5C(_smoothedLevel[0], false);
    else _drawNeedle(0, _smoothedLevel[0]);
  }
#endif
#endif
}




AnalogClockWidget::~AnalogClockWidget() {
  free(_backgroundPixels);
}

void AnalogClockWidget::init(uint16_t bgcolor) {
  Widget::init({0, 0, 1, WA_CENTER}, 0x1882, bgcolor);
  free(_backgroundPixels);
  _backgroundPixels = nullptr;
  _assetReady = _assetLoaded = false;
  _sourceWidth = _sourceHeight = 240;
  _imageWidth = _imageHeight = 0;
  _imageLeft = _imageTop = 0;
  _centerX = _centerY = 0.0f;
  _scale = 1.0f;
  _hourHand = {};
  _minHand = {};
  _secHand = {};
  _drawnHour = _drawnMin = _drawnSec = -1;
  _handsDrawn = false;
}

bool AnalogClockWidget::_loadBackground() {
  if (_assetLoaded) return _assetReady;
  _assetLoaded = true;
  _assetReady = loadRgb565Asset("/clock_dial_240.rgb565", _sourceWidth, _sourceHeight,
                                &_backgroundPixels, "Analog clock");
  return _assetReady;
}

bool AnalogClockWidget::_drawBackground() {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
  if (!_assetReady) return false;
  const bool ok = drawRgb565Scaled(_backgroundPixels, _sourceWidth, _sourceHeight,
                                   _imageLeft, _imageTop, _imageWidth, _imageHeight,
                                   _rowBuf, sizeof(_rowBuf) / sizeof(_rowBuf[0]), "Analog clock");
  if (!ok) _assetReady = false;
  return ok;
#else
  return false;
#endif
}

void AnalogClockWidget::_drawFallbackDial() {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
  const int16_t cx = lroundf(_centerX);
  const int16_t cy = lroundf(_centerY);
  const int16_t outerR = max<int16_t>(10, _imageWidth / 2 - 2);
  dsp.fillCircle(cx, cy, outerR, 0xC4C5);
  dsp.fillCircle(cx, cy, max<int16_t>(8, outerR - 4), 0xEF53);
  constexpr float pi = 3.14159265f;
  for (uint8_t i = 0; i < 12; ++i) {
    const float ang = i * (pi / 6.0f);
    const float ux = sinf(ang);
    const float uy = -cosf(ang);
    const int16_t r0 = outerR - 11;
    const int16_t r1 = outerR - 6;
    dsp.drawLine(cx + lroundf(ux * r0), cy + lroundf(uy * r0),
                 cx + lroundf(ux * r1), cy + lroundf(uy * r1), 0x1882);
  }
#endif
}

uint16_t AnalogClockWidget::_dialPixel(int16_t screenX, int16_t screenY) const {
  if (_assetReady && _backgroundPixels) {
    return sampleRgb565Scaled(_backgroundPixels, _sourceWidth, _sourceHeight,
                              _imageWidth, _imageHeight,
                              screenX - _imageLeft, screenY - _imageTop);
  }
  const float dx = screenX - _centerX;
  const float dy = screenY - _centerY;
  const float r2 = dx * dx + dy * dy;
  const float outerR = _imageWidth * 0.5f - 2.0f;
  const float innerR = max(8.0f, outerR - 4.0f);
  if (r2 <= innerR * innerR) return 0xEF53;
  if (r2 <= outerR * outerR) return 0xC4C5;
  return _bgcolor;
}

void AnalogClockWidget::_computeHandGeom(float angleRad, float length, float tailLen,
                                         float baseHalfW, float tipHalfW, HandGeom& out) const {
  out.ux = sinf(angleRad);
  out.uy = -cosf(angleRad);
  out.nx = cosf(angleRad);
  out.ny = sinf(angleRad);
  out.length = length;
  out.tailLen = tailLen;
  out.baseHalfW = baseHalfW;
  out.tipHalfW = tipHalfW;

  const float tipX = _centerX + out.ux * length;
  const float tipY = _centerY + out.uy * length;
  const float tailX = _centerX - out.ux * tailLen;
  const float tailY = _centerY - out.uy * tailLen;
  const float pad = max(baseHalfW, tipHalfW) + 3.5f * _scale + 1.0f;

  const int16_t maxX = _imageLeft + static_cast<int16_t>(_imageWidth) - 1;
  const int16_t maxY = _imageTop + static_cast<int16_t>(_imageHeight) - 1;
  out.minX = constrain(static_cast<int16_t>(floorf(min(tipX, tailX) - pad)), _imageLeft, maxX);
  out.maxX = constrain(static_cast<int16_t>(ceilf(max(tipX, tailX) + pad)), _imageLeft, maxX);
  out.minY = constrain(static_cast<int16_t>(floorf(min(tipY, tailY) - pad)), _imageTop, maxY);
  out.maxY = constrain(static_cast<int16_t>(ceilf(max(tipY, tailY) + pad)), _imageTop, maxY);
  out.valid = (out.minX <= out.maxX) && (out.minY <= out.maxY);
}

float AnalogClockWidget::_handCoverage(float px, float py, float cx, float cy, const HandGeom& hand) {
  const float dx = px - cx;
  const float dy = py - cy;
  const float s = dx * hand.ux + dy * hand.uy;
  if (s < -hand.tailLen - 1.0f || s > hand.length + 1.0f) return 0.0f;

  const float d = fabsf(dx * hand.nx + dy * hand.ny);
  const float halfW = s <= 0.0f
      ? hand.baseHalfW
      : hand.baseHalfW + (hand.tipHalfW - hand.baseHalfW) * (s / hand.length);
  if (d > halfW + 1.0f) return 0.0f;

  const float edgePerp = halfW + 0.5f - d;
  const float edgeTip = hand.length + 0.5f - s;
  const float edgeTail = s + hand.tailLen + 0.5f;
  return constrain(min(edgePerp, min(edgeTip, edgeTail)), 0.0f, 1.0f);
}

void AnalogClockWidget::_renderDirtyRect(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                                         const HandGeom& hourHand, const HandGeom& minHand,
                                         const HandGeom& secHand) {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
  const int16_t w = x1 - x0 + 1;
  if (w <= 0 || w > static_cast<int16_t>(sizeof(_rowBuf) / sizeof(_rowBuf[0]))) return;

  const float shOff = 1.5f * _scale;
  const float secShOff = 2.0f * _scale;
  const float capOuter = 5.8f * _scale;
  const float capInner = 2.5f * _scale;

  for (int16_t y = y0; y <= y1; ++y) {
    const float py = static_cast<float>(y);
    for (int16_t x = x0; x <= x1; ++x) {
      const float px = static_cast<float>(x);
      uint16_t color = _dialPixel(x, y);

      const float shHour = _handCoverage(px - shOff, py - shOff, _centerX, _centerY, hourHand);
      const float shMin = _handCoverage(px - shOff, py - shOff, _centerX, _centerY, minHand);
      const float shSec = _handCoverage(px - secShOff, py - secShOff, _centerX, _centerY, secHand);
      const float shadowCov = max(shHour, max(shMin, shSec));
      if (shadowCov > 0.0f) color = blendRGB565(color, 0x0000, shadowCov * 0.28f);

      const float covHour = _handCoverage(px, py, _centerX, _centerY, hourHand);
      if (covHour > 0.0f) color = blendRGB565(color, 0x1882, covHour);

      const float covMin = _handCoverage(px, py, _centerX, _centerY, minHand);
      if (covMin > 0.0f) color = blendRGB565(color, 0x1882, covMin);

      const float covSec = _handCoverage(px, py, _centerX, _centerY, secHand);
      if (covSec > 0.0f) color = blendRGB565(color, 0xC862, covSec);

      const float dist = hypotf(px - _centerX, py - _centerY);
      if (dist < capOuter + 1.0f) {
        const float capAlpha = constrain(capOuter - dist, 0.0f, 1.0f);
        if (capAlpha > 0.0f) color = blendRGB565(color, 0xC4C5, capAlpha);
        const float dotAlpha = constrain(capInner - dist, 0.0f, 1.0f);
        if (dotAlpha > 0.0f) color = blendRGB565(color, 0x20E1, dotAlpha);
      }

      _rowBuf[x - x0] = color;
    }
    dsp.drawRGBBitmap(x0, y, _rowBuf, static_cast<uint16_t>(w), 1);
  }
#endif
}

void AnalogClockWidget::draw(bool force) {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
  if (!_active || _imageWidth < 2) return;

  const int hour = network.timeinfo.tm_hour % 12;
  const int min = network.timeinfo.tm_min;
  const int sec = network.timeinfo.tm_sec;
  if (!force && _handsDrawn && hour == _drawnHour && min == _drawnMin && sec == _drawnSec) {
    return;
  }

  constexpr float pi = 3.14159265f;
  // Advance minute hand smoothly every 6 seconds (0.6 deg steps) to keep most 1s updates scoped to the second hand.
  const int minSmoothStep = sec / 6;
  const float hourAngle = (hour + min / 60.0f) * (pi / 6.0f);
  const float minAngle = (min + minSmoothStep * 0.1f) * (pi / 30.0f);
  const float secAngle = sec * (pi / 30.0f);

  HandGeom newHour{}, newMin{}, newSec{};
  _computeHandGeom(hourAngle, 54.0f * _scale, 11.0f * _scale, 3.2f * _scale, 1.6f * _scale, newHour);
  _computeHandGeom(minAngle, 80.0f * _scale, 14.0f * _scale, 2.4f * _scale, 1.1f * _scale, newMin);
  _computeHandGeom(secAngle, 88.0f * _scale, 19.0f * _scale, 1.05f * _scale, 0.55f * _scale, newSec);

  const bool minOrHourMoved = !_handsDrawn || force ||
      hour != _drawnHour || min != _drawnMin || (sec / 6) != (_drawnSec / 6);

  int16_t x0 = _imageLeft + static_cast<int16_t>(_imageWidth) - 1;
  int16_t y0 = _imageTop + static_cast<int16_t>(_imageHeight) - 1;
  int16_t x1 = _imageLeft;
  int16_t y1 = _imageTop;
  auto expandRect = [&](const HandGeom& g) {
    if (!g.valid) return;
    if (g.minX < x0) x0 = g.minX;
    if (g.minY < y0) y0 = g.minY;
    if (g.maxX > x1) x1 = g.maxX;
    if (g.maxY > y1) y1 = g.maxY;
  };

  expandRect(newSec);
  if (_handsDrawn) expandRect(_secHand);
  if (minOrHourMoved) {
    expandRect(newHour);
    expandRect(newMin);
    if (_handsDrawn) {
      expandRect(_hourHand);
      expandRect(_minHand);
    }
  }

  const int16_t capPad = static_cast<int16_t>(ceilf(7.0f * _scale));
  const int16_t maxImgX = _imageLeft + static_cast<int16_t>(_imageWidth) - 1;
  const int16_t maxImgY = _imageTop + static_cast<int16_t>(_imageHeight) - 1;
  x0 = std::max<int16_t>(_imageLeft, std::min<int16_t>(x0, static_cast<int16_t>(floorf(_centerX) - capPad)));
  y0 = std::max<int16_t>(_imageTop, std::min<int16_t>(y0, static_cast<int16_t>(floorf(_centerY) - capPad)));
  x1 = std::min<int16_t>(maxImgX, std::max<int16_t>(x1, static_cast<int16_t>(ceilf(_centerX) + capPad)));
  y1 = std::min<int16_t>(maxImgY, std::max<int16_t>(y1, static_cast<int16_t>(ceilf(_centerY) + capPad)));


  _renderDirtyRect(x0, y0, x1, y1, newHour, newMin, newSec);
  _hourHand = newHour;
  _minHand = newMin;
  _secHand = newSec;
  _drawnHour = hour;
  _drawnMin = min;
  _drawnSec = sec;
  _handsDrawn = true;
#endif
}

void AnalogClockWidget::_draw() {
#if !defined(DSP_LCD) && !defined(DSP_OLED)
  if (!_active) return;
  dsp.fillRect(0, 0, dsp.width(), dsp.height(), _bgcolor);

  _imageWidth = _imageHeight = min(dsp.width(), dsp.height());
  constexpr uint16_t maxRowBuf = sizeof(_rowBuf) / sizeof(_rowBuf[0]);
  if (_imageWidth < 2 || _imageWidth > maxRowBuf) return;

  _imageLeft = (static_cast<int16_t>(dsp.width()) - _imageWidth) / 2;
  _imageTop = (static_cast<int16_t>(dsp.height()) - _imageHeight) / 2;
  _scale = static_cast<float>(_imageWidth) / static_cast<float>(_sourceWidth);
  _centerX = _imageLeft + (_imageWidth - 1) * 0.5f;
  _centerY = _imageTop + (_imageHeight - 1) * 0.5f;

  if (_loadBackground()) {
    _drawBackground();
  } else {
    _drawFallbackDial();
  }

  _handsDrawn = false;
  _drawnHour = _drawnMin = _drawnSec = -1;
  draw(true);
#if defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
  confirmEyeDrawn();
#endif
#endif
}










/************************
      NUM & CLOCK
 ************************/
#if !defined(DSP_LCD)
  #if TIME_SIZE<19 //19->NOKIA
  const GFXfont* Clock_GFXfontPtr = nullptr;
  #define CLOCKFONT5x7
  #else
  const GFXfont* Clock_GFXfontPtr = &Clock_GFXfont;
  #endif
#endif //!defined(DSP_LCD)

#if !defined(CLOCKFONT5x7) && !defined(DSP_LCD)
  inline GFXglyph *pgm_read_glyph_ptr(const GFXfont *gfxFont, uint8_t c) {
    return gfxFont->glyph + c;
  }
  uint8_t _charWidth(unsigned char c){
    GFXglyph *glyph = pgm_read_glyph_ptr(&Clock_GFXfont, c - 0x20);
    return pgm_read_byte(&glyph->xAdvance);
  }
  uint16_t _textHeight(){
    GFXglyph *glyph = pgm_read_glyph_ptr(&Clock_GFXfont, '8' - 0x20);
    return pgm_read_byte(&glyph->height);
  }
#else //!defined(CLOCKFONT5x7) && !defined(DSP_LCD)
  uint8_t _charWidth(unsigned char c){
  #ifndef DSP_LCD
    return CHARWIDTH * TIME_SIZE;
  #else
    return 1;
  #endif
  }
  uint16_t _textHeight(){
    return CHARHEIGHT * TIME_SIZE;
  }
#endif
uint16_t _textWidth(const char *txt){
  uint16_t w = 0, l=strlen(txt);
  for(uint16_t c=0;c<l;c++) w+=_charWidth(txt[c]);
//  #if DSP_MODEL==DSP_ILI9225
//  return w+l;
//  #else
  return w;
//  #endif
}

/************************
      NUM WIDGET
 ************************/
NumWidget::~NumWidget() {
#ifdef PSFBUFFER
  delete _fb;
#endif
}

void NumWidget::init(WidgetConfig wconf, uint16_t buffsize, bool uppercase, uint16_t fgcolor, uint16_t bgcolor) {
  Widget::init(wconf, fgcolor, bgcolor);
  _buffsize = buffsize;
  _text = (char *) malloc(sizeof(char) * _buffsize);
  memset(_text, 0, _buffsize);
  _oldtext = (char *) malloc(sizeof(char) * _buffsize);
  memset(_oldtext, 0, _buffsize);
  _textwidth = _oldtextwidth = _oldleft = 0;
  _uppercase = uppercase;
  _textheight = TIME_SIZE/*wconf.textsize*/;
#ifdef PSFBUFFER
  uint16_t maxDigitWidth = 0;
  for (char digit = '0'; digit <= '9'; digit++) {
    const char digitText[] = { digit, '\0' };
    maxDigitWidth = max(maxDigitWidth, _textWidth(digitText));
  }
  uint16_t availableWidth = dsp.width();
  if (_config.align != WA_CENTER) {
    availableWidth = _config.left < dsp.width() ? dsp.width() - _config.left : 0;
  }
  uint16_t maxDigits = maxDigitWidth && _buffsize > 1
      ? min(static_cast<uint16_t>(_buffsize - 1), static_cast<uint16_t>(availableWidth / maxDigitWidth))
      : 0;
  uint16_t fbWidth = maxDigitWidth * maxDigits;
  if (fbWidth > 0 && _textheight > 0) {
    _fb = new psFrameBuffer(fbWidth, _textheight);
    if (_config.align == WA_CENTER) {
      _fbLeft = (dsp.width() - fbWidth) / 2;
    } else if (_config.align == WA_RIGHT) {
      _fbLeft = dsp.width() - fbWidth - _config.left;
    } else {
      _fbLeft = _config.left;
    }
    _fb->begin(&dsp, _fbLeft, _config.top - _textheight, fbWidth, _textheight, _bgcolor);
  }
#endif
}

void NumWidget::setText(const char* txt) {
  strlcpy(_text, txt, _buffsize);
  _getBounds();
  if (strcmp(_oldtext, _text) == 0) return;
  uint16_t realth = _textheight;
#if defined(DSP_OLED) && DSP_MODEL!=DSP_SSD1322
  if(Clock_GFXfontPtr==nullptr) realth = _textheight * 8; //CHARHEIGHT
#endif
  if (_active
#ifdef PSFBUFFER
      && (!_fb || !_fb->ready())
#endif
  )
  #ifndef CLOCKFONT5x7
    dsp.fillRect(_oldleft == 0 ? _realLeft() : min(_oldleft, _realLeft()),  _config.top-_textheight+1, max(_oldtextwidth, _textwidth), realth, _bgcolor);
  #else
    dsp.fillRect(_oldleft == 0 ? _realLeft() : min(_oldleft, _realLeft()),  _config.top, max(_oldtextwidth, _textwidth), realth, _bgcolor);
  #endif

  _oldtextwidth = _textwidth;
  _oldleft = _realLeft();
  if (_active) _draw();
}

void NumWidget::setText(int val, const char *format){
  char buf[_buffsize];
  snprintf(buf, _buffsize, format, val);
  setText(buf);
}

void NumWidget::_getBounds() {
  _textwidth= _textWidth(_text);
}

void NumWidget::_draw() {
#ifndef DSP_LCD
  if(!_active || TIME_SIZE<2) return;
#endif
  if(!_active) return;
#ifdef PSFBUFFER
  if (_fb && _fb->ready()) {
    _fb->clear();
    _fb->setTextSize(Clock_GFXfontPtr == nullptr ? TIME_SIZE : 1);
    _fb->setFont(Clock_GFXfontPtr);
    _fb->setTextColor(_fgcolor, _bgcolor);
    _fb->setCursor(_realLeft() - _fbLeft, _textheight);
    _fb->print(_text);
    _fb->setFont();
    _fb->display();
    dsp.setFont();
    strlcpy(_oldtext, _text, _buffsize);
    return;
  }
#endif
#ifndef DSP_LCD
  dsp.setTextSize(Clock_GFXfontPtr==nullptr?TIME_SIZE:1);
  dsp.setFont(Clock_GFXfontPtr);
  dsp.setTextColor(_fgcolor, _bgcolor);
#endif
  dsp.setCursor(_realLeft(), _config.top);
  dsp.print(_text);
  strlcpy(_oldtext, _text, _buffsize);
  dsp.setFont();
}

/**************************
      PROGRESS WIDGET
 **************************/
void ProgressWidget::_progress() {
  char buf[_width + 1];
  snprintf(buf, _width, "%*s%.*s%*s", _pg <= _barwidth ? 0 : _pg - _barwidth, "", _pg <= _barwidth ? _pg : 5, ".....", _width - _pg, "");
  _pg++; if (_pg >= _width + _barwidth) _pg = 0;
  setText(buf);
}

bool ProgressWidget::_checkDelay(int m, uint32_t &tstamp) {
  if (millis() - tstamp > m) {
    tstamp = millis();
    return true;
  } else {
    return false;
  }
}

void ProgressWidget::loop() {
  if (_checkDelay(_speed, _scrolldelay)) {
    _progress();
  }
}

void BluetoothWidget::init(uint16_t fgcolor, uint16_t bgcolor){
  Widget::init({0, 0, 0, WA_CENTER}, fgcolor, bgcolor);
  _backgroundVisible = true;
  _activityBlinking = false;
  _activityStart = 0;
}

void BluetoothWidget::setBackgroundVisible(bool visible){
  if (_backgroundVisible == visible) return;
  _backgroundVisible = visible;
  if (_active && !_locked) _draw();
}

void BluetoothWidget::resetActivityBlink(){
  _activityBlinking = false;
  _activityStart = 0;
  setBackgroundVisible(true);
}

void BluetoothWidget::loop(){
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  static bool lastConnected = false;
  const bool connected = (btBridge.state().status.connection == JBT_CONN_CONNECTED);
  if (connected != lastConnected) {
    lastConnected = connected;
    if (_active && !_locked) _draw();
  }
#endif
}

void BluetoothWidget::_draw(){
#ifndef DSP_LCD
  if(!_active) return;
  const int16_t side = min(dsp.width(), dsp.height());
  const int16_t iconHeight = side * 53 / 100;
  const int16_t iconWidth = iconHeight * 3 / 4;
  const uint8_t textSize = side / 75 < 1 ? 1 : (side / 75 > 3 ? 3 : side / 75);
  const int16_t textWidth = 9 * 6 * textSize;
  const int16_t markSize = max<uint8_t>(4, textSize * 2);
  const int16_t gap = side * 9 / 100;
  const int16_t contentHeight = iconHeight + gap + 8 * textSize;
  const int16_t iconTop = (dsp.height() - contentHeight) / 2;
  const int16_t iconLeft = (dsp.width() - iconWidth) / 2;
  const int16_t centerX = dsp.width() / 2;
  const int16_t centerY = iconTop + iconHeight / 2;
  const int16_t halfHeight = iconHeight * 43 / 100;
  const int16_t halfWidth = iconWidth * 30 / 100;
  dsp.fillRoundRect(iconLeft, iconTop, iconWidth, iconHeight, iconWidth / 2,
                    _backgroundVisible ? 0x2DB4 : _bgcolor);
  for(int8_t offset = -3; offset <= 3; ++offset){
    dsp.drawLine(centerX + offset, centerY - halfHeight, centerX + offset, centerY + halfHeight, _fgcolor);
    dsp.drawLine(centerX + offset, centerY, centerX + halfWidth + offset, centerY - halfHeight / 2, _fgcolor);
    dsp.drawLine(centerX + halfWidth + offset, centerY - halfHeight / 2, centerX + offset, centerY - halfHeight, _fgcolor);
    dsp.drawLine(centerX + offset, centerY, centerX + halfWidth + offset, centerY + halfHeight / 2, _fgcolor);
    dsp.drawLine(centerX + halfWidth + offset, centerY + halfHeight / 2, centerX + offset, centerY + halfHeight, _fgcolor);
    dsp.drawLine(centerX + offset, centerY, centerX - halfWidth + offset, centerY - halfHeight / 2, _fgcolor);
    dsp.drawLine(centerX + offset, centerY, centerX - halfWidth + offset, centerY + halfHeight / 2, _fgcolor);
  }

  uint16_t labelColor = _fgcolor;
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  if (btBridge.state().status.connection == JBT_CONN_CONNECTED) {
    labelColor = 0x3DDF; // Ярко-синий цвет при активном подключении устройства
  }
#endif

  const int16_t fullWidth = textWidth + markSize + 3;
  const int16_t textLeft = (dsp.width() - fullWidth) / 2;
  const int16_t textTop = iconTop + iconHeight + gap;
  dsp.setFont();
  dsp.setTextSize(textSize);
  dsp.setTextColor(labelColor, _bgcolor);
  dsp.setCursor(textLeft, textTop);
  dsp.print("Bluetooth");
  const int16_t markRadius = markSize / 2;
  const int16_t markCenterX = textLeft + textWidth + markRadius + 2;
  const int16_t markCenterY = textTop + markRadius;
  dsp.drawCircle(markCenterX, markCenterY, markRadius, labelColor);
  dsp.setTextSize(1);
  dsp.setCursor(markCenterX - 2, markCenterY - 4);
  dsp.print("R");
#endif
}


/**************************
      CLOCK WIDGET
 **************************/
void ClockWidget::init(WidgetConfig wconf, uint16_t fgcolor, uint16_t bgcolor){
  Widget::init(wconf, fgcolor, bgcolor);
  _timeheight = _textHeight();
  _fullclock = TIME_SIZE>35 || DSP_MODEL==DSP_ILI9225 || DSP_MODEL==DSP_ST7735;		// *****************
  if(_fullclock) _superfont = TIME_SIZE / 17; //magick
  else if(TIME_SIZE==19 || TIME_SIZE==2) _superfont=1;
  else _superfont=0;
  _space = (5*_superfont)/2; //magick
  #ifndef HIDE_DATE
  if(_fullclock){
    _dateheight = _superfont<3?1:2;								// *********************************
    _clockheight = _timeheight + _space + CHARHEIGHT * _dateheight;
  } else {
    _clockheight = _timeheight;
  }
  #else
    _clockheight = _timeheight;
  #endif
  _getTimeBounds();
#ifdef PSFBUFFER
  _fb = new psFrameBuffer(dsp.width(), dsp.height());
  _begin();
#endif
}

void ClockWidget::_begin(){
#ifdef PSFBUFFER
  _fb->begin(&dsp, _clockleft, _config.top-_timeheight, _clockwidth, _clockheight+1, config.theme.background);
#endif
}

bool ClockWidget::_getTime(){
  strftime(_timebuffer, sizeof(_timebuffer), "%H:%M", &network.timeinfo);
  bool ret = network.timeinfo.tm_sec==0 || _forceflag!=network.timeinfo.tm_year;
  _forceflag = network.timeinfo.tm_year;
  return ret;
}

uint16_t ClockWidget::_left(){
  if(_fb->ready()) return 0; else return _clockleft;
}
uint16_t ClockWidget::_top(){
  if(_fb->ready()) return _timeheight; else return _config.top;
}

void ClockWidget::_getTimeBounds() {
  _timewidth = _textWidth(_timebuffer);
  uint8_t fs = _superfont>0?_superfont:TIME_SIZE;
  uint16_t rightside = (DSP_MODEL==DSP_ST7735)?0:(CHARWIDTH * fs * 2); // seconds	// *************************
  if(_fullclock){
    rightside += (DSP_MODEL==DSP_ST7735)?0:(_space*2+1); //2space+vline	// *********************************
    _clockwidth = _timewidth+rightside;
  } else {
    if(_superfont==0)
      _clockwidth = _timewidth;
    else
      _clockwidth = _timewidth + rightside;
  }
  switch(_config.align){
    case WA_LEFT: _clockleft = _config.left; break;
    case WA_RIGHT: _clockleft = dsp.width()-_clockwidth-_config.left; break;
    default:
      _clockleft = (dsp.width()/2 - _clockwidth/2)+_config.left;
      break;
  }
  char buf[4];
  strftime(buf, 4, "%H", &network.timeinfo);
  _dotsleft=_textWidth(buf);
}

#ifndef DSP_LCD

Adafruit_GFX& ClockWidget::getRealDsp(){
#ifdef PSFBUFFER
  if (_fb && _fb->ready()) return *_fb;
#endif
  return dsp;
}

void ClockWidget::_printClock(bool force){
  auto& gfx = getRealDsp();
  gfx.setTextSize(Clock_GFXfontPtr==nullptr?TIME_SIZE:1);
  gfx.setFont(Clock_GFXfontPtr);
  bool clockInTitle=!config.isScreensaver && _config.top<_timeheight; //DSP_SSD1306x32

  if(force){
    _clearClock();
    _getTimeBounds();
    #ifndef DSP_OLED
    if(CLOCKFONT_MONO) {
      gfx.setTextColor(config.theme.clockbg, config.theme.background);
      gfx.setCursor(_left(), _top());
      gfx.print("88:88");
    }
    #endif
    if(clockInTitle)
      gfx.setTextColor(config.theme.meta, config.theme.metabg);
    else
      gfx.setTextColor(config.theme.clock, config.theme.background);
      gfx.setCursor(_left(), _top());
      gfx.print(_timebuffer);
      if(_fullclock){
      // lines, date & dow
      bool fullClockOnScreensaver = (!config.isScreensaver || (_fb->ready() && FULL_SCR_CLOCK));
      _linesleft = _left()+_timewidth+_space;
      if(fullClockOnScreensaver){
        gfx.setFont();
        gfx.setTextSize(_superfont);
   #if DSP_MODEL!=DSP_ST7735    
        gfx.drawFastVLine(_linesleft, _top()-_timeheight, _timeheight, config.theme.div);
        gfx.drawFastHLine(_linesleft, _top()-(_timeheight)/2, CHARWIDTH * _superfont * 2 + _space, config.theme.div);
        gfx.setCursor(_linesleft+_space+1, _top()-CHARHEIGHT * _superfont);
        gfx.setTextColor(config.theme.dow, config.theme.background);
        gfx.print(utf8Rus(LANG::dow[network.timeinfo.tm_wday], false));
   #endif
        sprintf(_tmp, "%2d %s %d", network.timeinfo.tm_mday,LANG::mnths[network.timeinfo.tm_mon], network.timeinfo.tm_year+1900);
        #ifndef HIDE_DATE
          strlcpy(_datebuf, utf8Rus(_tmp, false), sizeof(_datebuf));								// ********************************
          uint16_t _datewidth = strlen(_datebuf) * CHARWIDTH*_dateheight;
   #if DSP_MODEL==DSP_ST7735
            _datewidth += 30;
   #endif
          gfx.setTextSize(_dateheight);
          #if DSP_MODEL==DSP_GC9A01A
            int16_t dateLeft = (static_cast<int16_t>(dsp.width()) - static_cast<int16_t>(_datewidth)) / 2;
            #ifdef PSFBUFFER
              if (_fb && _fb->ready()) dateLeft -= _clockleft;
            #endif
            gfx.setCursor(dateLeft, _top() + _space);
          #else
            gfx.setCursor(_left()+(_clockwidth - _datewidth)/2, _top() + _space);						// ********************************
          #endif
          gfx.setTextColor(config.theme.date, config.theme.background);
          gfx.print(_datebuf);
   #if DSP_MODEL==DSP_ST7735
            gfx.setTextColor(config.theme.dow, config.theme.background);
            sprintf(_tmp, " (%s)", LANG::dow[network.timeinfo.tm_wday]);
            strlcpy(_datebuf, utf8Rus(_tmp, false), sizeof(_datebuf));
            gfx.print(_datebuf);
   #endif
        #endif
      }
    }
  }

  if((_fullclock || _superfont>0) && DSP_MODEL!=DSP_ST7735){								// ********************************
    gfx.setFont();
    gfx.setTextSize(_superfont);
    if(!_fullclock){
      #ifndef CLOCKFONT5x7
      gfx.setCursor(_left()+_timewidth+_space, _top()-_timeheight+_space);
      #else
      gfx.setCursor(_left()+_timewidth+_space, _top());
      #endif
    }else{
      gfx.setCursor(_linesleft+_space+1, _top()-_timeheight);
    }
    gfx.setTextColor(config.theme.seconds, config.theme.background);
    sprintf(_tmp, "%02d", network.timeinfo.tm_sec);
    gfx.print(_tmp);
  }

  gfx.setTextSize(Clock_GFXfontPtr==nullptr?TIME_SIZE:1);
  gfx.setFont(Clock_GFXfontPtr);
  #ifndef DSP_OLED
    gfx.setTextColor(dots ? config.theme.clock : (CLOCKFONT_MONO?config.theme.clockbg:config.theme.background), config.theme.background);
  #else
    if(clockInTitle)
      gfx.setTextColor(dots ? config.theme.meta:config.theme.metabg, config.theme.metabg);
    else
      gfx.setTextColor(dots ? config.theme.clock:config.theme.background, config.theme.background);
  #endif
  dots=!dots;
  gfx.setCursor(_left()+_dotsleft, _top());
  gfx.print(":");
  gfx.setFont();
  if(_fb->ready()) _fb->display();
}

void ClockWidget::_clearClock(){
#ifdef PSFBUFFER
  if(_fb->ready()) _fb->clear();
  else
#endif
#ifndef CLOCKFONT5x7
  dsp.fillRect(_left(), _top()-_timeheight, _clockwidth, _clockheight+1, config.theme.background);
#else
  dsp.fillRect(_left(), _top(), _clockwidth+1, _clockheight+1, config.theme.background);
#endif
#if DSP_MODEL==DSP_GC9A01A && !defined(HIDE_DATE)
  if(_fullclock && _datebuf[0]) {
    auto& gfx = getRealDsp();
    const uint16_t dateWidth = strlen(_datebuf) * CHARWIDTH * _dateheight;
    int16_t dateLeft = (static_cast<int16_t>(dsp.width()) - static_cast<int16_t>(dateWidth)) / 2;
    #ifdef PSFBUFFER
      if(_fb && _fb->ready()) dateLeft -= _clockleft;
    #endif
    gfx.fillRect(dateLeft, _top() + _space, dateWidth, CHARHEIGHT * _dateheight,
                 config.theme.background);
  }
#endif
}

void ClockWidget::clearDate(){
#if DSP_MODEL==DSP_GC9A01A && !defined(HIDE_DATE)
  if(!_active || config.isScreensaver || !_fullclock || !_datebuf[0]) return;
  uint16_t dateWidth = strlen(_datebuf) * CHARWIDTH * _dateheight;
  int16_t dateLeft = (static_cast<int16_t>(dsp.width()) - static_cast<int16_t>(dateWidth)) / 2;
  dsp.fillRect(dateLeft, _config.top + _space, dateWidth, CHARHEIGHT * _dateheight, config.theme.background);
#endif
}

void ClockWidget::draw(bool force){
  if(!_active) return;
  _printClock(_getTime() || force);
}

void ClockWidget::_draw(){
  if(!_active) return;
  _printClock(true);
#if defined(BRIGHTNESS_PIN) && BRIGHTNESS_PIN != 255
  if (config.isScreensaver) {
    confirmEyeDrawn();
  }
#endif
}

void ClockWidget::_reset(){
#ifdef PSFBUFFER
  if(_fb->ready()) {
    _getTimeBounds();
    _fb->move(_clockleft, _config.top-_timeheight, _clockwidth, _clockheight+1, false);
  }
#endif
}


void ClockWidget::_clear(){
  _clearClock();
}
#else //#ifndef DSP_LCD

void ClockWidget::_printClock(bool force){
  strftime(_timebuffer, sizeof(_timebuffer), "%H:%M", &network.timeinfo);
  if(force){
    dsp.setCursor(dsp.width()-5, 0);
    dsp.print(_timebuffer);
  }
  dsp.setCursor(dsp.width()-5+2, 0);
  dsp.print((network.timeinfo.tm_sec % 2 == 0)?":":" ");
}

void ClockWidget::_clearClock(){}

void ClockWidget::clearDate(){}

void ClockWidget::draw(bool force){
  if(!_active) return;
  _printClock(true);
}
void ClockWidget::_draw(){
  if(!_active) return;
  _printClock(true);
}
void ClockWidget::_reset(){}
void ClockWidget::_clear(){}
#endif //#ifndef DSP_LCD

/**************************
      BITRATE WIDGET
 **************************/
void BitrateWidget::init(BitrateConfig bconf, uint16_t fgcolor, uint16_t bgcolor){
  Widget::init(bconf.widget, fgcolor, bgcolor);
  _dimension = bconf.dimension;
  _bitrate = 0;
  _format = BF_UNKNOWN;
  _charSize(bconf.widget.textsize, _charWidth, _textheight);
  memset(_buf, 0, 6);
}

void BitrateWidget::setBitrate(uint16_t bitrate){
  _bitrate = bitrate;
//  if(_bitrate>999) _bitrate=999;
  if(_bitrate > 20000)  _bitrate = _bitrate / 1000;
  _draw();
}

void BitrateWidget::setFormat(BitrateFormat format){
  _format = format;
  _draw();
}

//TODO move to parent
void BitrateWidget::_charSize(uint8_t textsize, uint8_t& width, uint16_t& height){
#ifndef DSP_LCD
  width = textsize * CHARWIDTH;
  height = textsize * CHARHEIGHT;
#else
  width = 1;
  height = 1;
#endif
}

// ���������� ���������� ��� ���������� ������� ����������� �� ������ _reset()
static uint16_t blockLastBitrate = 9999;
static BitrateFormat blockLastFormat = BF_UNKNOWN;
static bool blockForceFirstDraw = true;

void BitrateWidget::_draw(){
 
  if(!_active || player.status()!=PLAYING) return;

#if DSP_MODEL==DSP_GC9A01A
  // ===== GC9A01A: ����� + ������� � ���� ������, ��� ���������� =====
  const char* fmt = "";
  switch(_format){
    case BF_MP3:  fmt = "mp3"; break;
    case BF_AAC:  fmt = "aac"; break;
    case BF_FLAC: fmt = "flc"; break;
    case BF_WAV:  fmt = "wav"; break;
    case BF_OGG:  fmt = "ogg"; break;
    case BF_VOR:  fmt = "vor"; break;
    case BF_OPU:  fmt = "opu"; break;
    default: break;
  }

  char brbuf[8];
  if(_bitrate == 0) {
    snprintf(brbuf, sizeof(brbuf), "---");
  } else if(_bitrate < 999) {
    snprintf(brbuf, sizeof(brbuf), "%d", _bitrate);
  } else { 
    float _br = (float)_bitrate / 1000; 
    snprintf(brbuf, sizeof(brbuf), "%.1f", _br); 
  }

  char line[24];
  if(_format == BF_UNKNOWN || _bitrate == 0) {
    snprintf(line, sizeof(line), "--- --- ---   "); 
  } else {
    snprintf(line, sizeof(line), "%s %s KBS  ", fmt, brbuf);
  }

  dsp.setFont();
  dsp.setTextSize(_config.textsize);
  dsp.setTextColor(_fgcolor, _bgcolor);

  uint16_t tw = strlen(line) * _charWidth;
  uint16_t x;
  switch(_config.align){
    case WA_CENTER: x = (dsp.width() - tw) / 2; break;
    case WA_RIGHT:  x = dsp.width() - tw - _config.left; break;
    default:        x = _config.left; break;
  }
  dsp.setCursor(x, _config.top);
  dsp.print(line);

#else
  // ===== ST7789_170 � ��������� �������: ������� ��������� ��� �������� =====

  // ��������� ��������� ����� ������ �������, ����� ��������� ���������
  char codecBuf[5];
  if (player.status() != PLAYING) {
    strlcpy(codecBuf, "...", sizeof(codecBuf));
  } else {
    switch(_format){
      case BF_MP3:  strlcpy(codecBuf, "mp3", sizeof(codecBuf)); break;
      case BF_AAC:  strlcpy(codecBuf, "aac", sizeof(codecBuf)); break;
      case BF_FLAC: strlcpy(codecBuf, "flc", sizeof(codecBuf)); break;
      case BF_WAV:  strlcpy(codecBuf, "wav", sizeof(codecBuf)); break;
      case BF_OGG:  strlcpy(codecBuf, "ogg", sizeof(codecBuf)); break;
      case BF_VOR:  strlcpy(codecBuf, "vor", sizeof(codecBuf)); break;
      case BF_OPU:  strlcpy(codecBuf, "opu", sizeof(codecBuf)); break;
      default:      strlcpy(codecBuf, "...", sizeof(codecBuf)); break;
    }
  }

  // ������ �� ��������: ���� ������� � ����� �� ����������, 
  // ��������� ������� � �� ������� ������� ������ fillRect-��!
  if (!blockForceFirstDraw && _bitrate == blockLastBitrate && _format == blockLastFormat) {
    return; 
  }

  // ��������� �������� � ������
  blockLastBitrate = _bitrate;
  blockLastFormat = _format;
  blockForceFirstDraw = false;

  // 1. ������� ������� ���������� ������� ����� ���������� (��� �������) ������ ����
  dsp.fillRect(_config.left + 1, _config.top + 1, _dimension - 2, _dimension / 2 - 1, _bgcolor);

  // 2. ������� ������� ���������� ������ ����� ���������� (��� �����) ������ ����� (��������)
  dsp.fillRect(_config.left + 1, _config.top + _dimension / 2 + 1, _dimension - 2, _dimension / 2 - 2, _fgcolor);

  // ��������������� ����� � ����������� ������ ��������� ��������
  dsp.drawRect(_config.left, _config.top, _dimension, _dimension, _fgcolor);
  dsp.drawFastHLine(_config.left, _config.top + _dimension / 2, _dimension, _fgcolor);

  dsp.setFont();
  dsp.setTextSize(_config.textsize);
  
  // --- ��������� �������� (����) ---
  dsp.setTextColor(_fgcolor, _bgcolor);

  if (player.status() != PLAYING || _bitrate == 0) {
    snprintf(_buf, 6, "---");
  } else if(_bitrate < 999) {
    snprintf(_buf, 6, "%d", _bitrate);
  } else {
    float _br = (float)_bitrate / 1000;
    snprintf(_buf, 6, "%.1f", _br);
  }

  uint16_t activeLen = strlen(_buf);
  uint16_t startX = _config.left + _dimension / 2 - (_charWidth * activeLen) / 2 + 1;

  dsp.setCursor(startX, _config.top + _dimension / 4 - _textheight/2 + 2);
  dsp.print(_buf);

  // --- ��������� ������ (���) ---
  dsp.setTextColor(_bgcolor, _fgcolor);

  // ������ ������ X ��� ������
  uint16_t codecLen = strlen(codecBuf);
  uint16_t codecX = _config.left + _dimension / 2 - (_charWidth * codecLen) / 2 + 1;

  dsp.setCursor(codecX, _config.top + _dimension - _dimension / 4 - _textheight / 2);
  dsp.print(codecBuf);
#endif
}

void BitrateWidget::_clear() {
#if DSP_MODEL==DSP_GC9A01A
  // ��� GC9A01A � ������� ������� ������� ��� ������ "mp3 128"
  dsp.fillRect(_config.left, _config.top, dsp.width() - _config.left, _textheight, _bgcolor);
#else
  dsp.fillRect(_config.left, _config.top, _dimension*1.08, _dimension, _bgcolor);
#endif
}

void BitrateWidget::_reset() {
  blockForceFirstDraw = true;
  blockLastBitrate = 9999;
  blockLastFormat = BF_UNKNOWN;
}








/**************************
      PLAYLIST WIDGET
 **************************/
void PlayListWidget::init(ScrollWidget* current){
  Widget::init({0, 0, 0, WA_LEFT}, 0, 0);
  _current = current;
  #ifndef DSP_LCD
  _plItemHeight = playlistConf.widget.textsize*(CHARHEIGHT-1)+playlistConf.widget.textsize*4;
  _plTtemsCount = round((float)dsp.height()/_plItemHeight);
  if(_plTtemsCount%2==0) _plTtemsCount++;
  _plCurrentPos = _plTtemsCount/2;
  _plYStart = (dsp.height() / 2 - _plItemHeight / 2) - _plItemHeight * (_plTtemsCount - 1) / 2 + playlistConf.widget.textsize*2;
  #else
  _plTtemsCount = PLMITEMS;
  _plCurrentPos = 1;
  #endif
}

uint8_t PlayListWidget::_fillPlMenu(int from, uint8_t count) {
  int     ls      = from;
  uint8_t c       = 0;
  bool    finded  = false;
  if (config.playlistLength() == 0) {
    while (c < count) _printPLitem(c++, "");
    return c;
  }
  File playlist = config.SDPLFS()->open(config.realPlaylistPath(), "r");
  File index = config.SDPLFS()->open(config.realIndexPath(), "r");
  while (true) {
    if (ls < 1) {
      ls++;
      _printPLitem(c, "");
      c++;
      continue;
    }
    if (!finded) {
      index.seek((ls - 1) * 4, SeekSet);
      uint32_t pos;
      index.readBytes((char *) &pos, 4);
      finded = true;
      index.close();
      playlist.seek(pos, SeekSet);
    }
    bool pla = true;
    while (pla) {
      pla = playlist.available();
      String stationName = playlist.readStringUntil('\n');
      stationName = stationName.substring(0, stationName.indexOf('\t'));
      if(config.store.numplaylist && stationName.length()>0) stationName = String(from+c)+" "+stationName;
      _printPLitem(c, stationName.c_str());
      c++;
      if (c >= count) break;
    }
    break;
  }
  while (c < count) _printPLitem(c++, "");
  playlist.close();
  return c;
}
#ifndef DSP_LCD
void PlayListWidget::drawPlaylist(uint16_t currentItem) {
  _fillPlMenu(currentItem - _plCurrentPos, _plTtemsCount);
}

void PlayListWidget::_printPLitem(uint8_t pos, const char* item){
  char line[BUFLEN];
  const uint16_t left = TFT_FRAMEWDT;
  const uint16_t charWidth = CHARWIDTH * playlistConf.widget.textsize;
  uint16_t maxChars = charWidth && dsp.width() > left
      ? (dsp.width() - left) / charWidth
      : 0;
  maxChars = min(maxChars, (uint16_t)(sizeof(line) - 1));
  const char* translatedItem = utf8Rus(item, false);
  uint16_t length = 0;
  while (length < maxChars && translatedItem[length]) {
    line[length] = translatedItem[length];
    length++;
  }
  while (length < maxChars) line[length++] = ' ';
  line[length] = '\0';

  dsp.setFont();
  dsp.setTextSize(playlistConf.widget.textsize);
  if (pos == _plCurrentPos) {
    dsp.setTextColor(config.theme.plcurrent, config.theme.plcurrentbg);
  } else {
    uint8_t plColor = (abs(pos - _plCurrentPos)-1)>4?4:abs(pos - _plCurrentPos)-1;
    dsp.setTextColor(config.theme.playlist[plColor], config.theme.background);
  }
  dsp.setCursor(left, _plYStart + pos * _plItemHeight);
  dsp.print(line);
}
#else
void PlayListWidget::_printPLitem(uint8_t pos, const char* item){
  if (pos == _plCurrentPos) {
    _current->setText(item);
  } else {
    dsp.setCursor(1, pos);
    char tmp[dsp.width()] = {0};
    strlcpy(tmp, utf8Rus(item, false), dsp.width());
    dsp.print(tmp);
  }
}

void PlayListWidget::drawPlaylist(uint16_t currentItem) {
  dsp.clear();
  _fillPlMenu(currentItem - _plCurrentPos, _plTtemsCount);
  dsp.setCursor(0,1);
  dsp.write(uint8_t(126));
}
#endif


#endif // #if DSP_MODEL!=DSP_DUMMY
