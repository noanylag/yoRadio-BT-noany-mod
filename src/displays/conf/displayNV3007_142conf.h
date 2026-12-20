/*************************************************************************************
    NV3007 428x142 display configuration (20 VU segments, Clock aligned, Short title2).
*************************************************************************************/

#ifndef displayNV3007_142conf_h
#define displayNV3007_142conf_h

#define DSP_WIDTH       428
#define DSP_HEIGHT      142
#define TFT_FRAMEWDT    4
#define MAX_WIDTH       (DSP_WIDTH - TFT_FRAMEWDT * 2)

#if BITRATE_FULL
  #define TITLE_FIX 42  // Ширина блока битрейта справа
#else
  #define TITLE_FIX 0
#endif

// Увеличен резерв места справа под часы (130px) + битрейт, чтобы бегущие строки не наезжали на часы
#define CLOCK_SPACE     130
#define RIGHT_BLOCK_W   (TITLE_FIX + CLOCK_SPACE)

#define bootLogoTop     28

#define HIDE_DATE
//#define RSSI_DIGIT true
//#define HIDE_IP
//#define HIDE_TITLE2
//#define HIDE_HEAPBAR
//#define HIDE_VU

#if (BATTERY_ON)
  #define RSSI_DIGIT true
#endif

// Настройки батареи (в правом нижнем углу)
#define BatX            384
#define BatY            118
#define BatFS           2
#define ProcX           382
#define ProcY           101
#define ProcFS          2
#define VoltX           255
#define VoltY           124
#define VoltFS          1

/* SCROLLS */
const ScrollConfig metaConf     PROGMEM = {{ TFT_FRAMEWDT, TFT_FRAMEWDT, 3, WA_LEFT }, 140, false, MAX_WIDTH, 5000, 5, 30 };
// Первая строка трека ограничена до левого края часов
const ScrollConfig title1Conf   PROGMEM = {{ TFT_FRAMEWDT, 30, 2, WA_LEFT }, 140, false, MAX_WIDTH - RIGHT_BLOCK_W, 5000, 4, 30 };
// Вторая строка трека сделана еще короче справа (- 10px), чтобы гарантированно не перекрывать часы
const ScrollConfig title2Conf   PROGMEM = {{ TFT_FRAMEWDT, 49, 2, WA_LEFT }, 140, false, MAX_WIDTH - RIGHT_BLOCK_W - 10, 5000, 4, 30 };
const ScrollConfig playlistConf PROGMEM = {{ TFT_FRAMEWDT, 112, 2, WA_LEFT }, 140, true, MAX_WIDTH, 1000, 4, 30 };
const ScrollConfig apTitleConf  PROGMEM = {{ TFT_FRAMEWDT, TFT_FRAMEWDT, 3, WA_CENTER }, 140, false, MAX_WIDTH, 0, 4, 20 };
const ScrollConfig apSettConf   PROGMEM = {{ TFT_FRAMEWDT, DSP_HEIGHT - 18, 2, WA_LEFT }, 140, false, MAX_WIDTH, 0, 4, 30 };
// Погода немного опущена (Y = 74), чтобы дать запас места под опущенные часы
const ScrollConfig weatherConf  PROGMEM = {{ TFT_FRAMEWDT, 74, 2, WA_LEFT }, 250, false, MAX_WIDTH, 0, 4, 30 };

/* BACKGROUNDS */
const FillConfig metaBGConf     PROGMEM = {{ 0, 0, 0, WA_LEFT }, DSP_WIDTH, 28, false };
const FillConfig metaBGConfInv  PROGMEM = {{ 0, 28, 0, WA_LEFT }, DSP_WIDTH, 2, false };
// Полоса громкости и буфер оставлены без изменений
const FillConfig volbarConf     PROGMEM = {{ TFT_FRAMEWDT, DSP_HEIGHT - 7, 0, WA_LEFT }, BATTERY_ON ? 376 : MAX_WIDTH, 4, true };
const FillConfig playlBGConf    PROGMEM = {{ 0, 107, 0, WA_LEFT }, DSP_WIDTH, 24, false };
const FillConfig heapbarConf    PROGMEM = {{ TFT_FRAMEWDT, DSP_HEIGHT - 2, 0, WA_LEFT }, BATTERY_ON ? 376 : MAX_WIDTH, 2, false };

/* WIDGETS */
const WidgetConfig bootstrConf  PROGMEM = { 0, DSP_HEIGHT - 20, 1, WA_CENTER };
const WidgetConfig bitrateConf  PROGMEM = { TFT_FRAMEWDT, 30, 2, WA_RIGHT };
// IP, громкость и Wi-Fi внизу без изменений
const WidgetConfig iptxtConf    PROGMEM = { TFT_FRAMEWDT, DSP_HEIGHT - 18, 1, WA_LEFT };
const WidgetConfig voltxtConf   PROGMEM = { 210, DSP_HEIGHT - 16, 1, WA_LEFT };
const WidgetConfig rssiConf     PROGMEM = { BATTERY_ON ? 48 : TFT_FRAMEWDT, DSP_HEIGHT - 18, 1, WA_RIGHT };
const WidgetConfig numConf      PROGMEM = { 0, 112, 0, WA_CENTER };
const WidgetConfig apNameConf   PROGMEM = { 0, 36, 2, WA_CENTER };
const WidgetConfig apName2Conf  PROGMEM = { 0, 56, 2, WA_CENTER };
const WidgetConfig apPassConf   PROGMEM = { 0, 83, 2, WA_CENTER };
const WidgetConfig apPass2Conf  PROGMEM = { 0, 103, 2, WA_CENTER };
const WidgetConfig bootWdtConf  PROGMEM = { 0, DSP_HEIGHT - 40, 1, WA_CENTER };
#ifdef CPU_LOAD
  const WidgetConfig cpuConf    PROGMEM = { 95, DSP_HEIGHT - 18, 1, WA_LEFT };
#endif

const ProgressConfig bootPrgConf    PROGMEM = { 90, 10, 4 };
// Полный битрейт вплотную у правого края
const BitrateConfig fullbitrateConf PROGMEM = {{ DSP_WIDTH - TITLE_FIX - TFT_FRAMEWDT, 30, 2, WA_CENTER }, TITLE_FIX };

// Часы опущены на Y = 72 для выравнивания по нижнему краю квадрата битрейта
const WidgetConfig clockConf    PROGMEM = { TITLE_FIX + 8, 72, 0, WA_RIGHT };

// VU-метр: координаты (9, 94), количество сегментов увеличено в 2 раза (с 10 до 20), зазор уменьшен до 2px
const WidgetConfig vuConf       PROGMEM = { 9, 94, 1, WA_CENTER };
const VUBandsConfig bandsConf   PROGMEM = { 200, 22, 2, 2, 20, 8 };

/* STRINGS */
const char numtxtFmt[]          PROGMEM = "%d";
const char rssiFmt[]            PROGMEM = "WiFi %ddBm";
const char iptxtFmt[]           PROGMEM = "%s";
const char voltxtFmt[]          PROGMEM = "\023\025%d%%";
const char bitrateFmt[]         PROGMEM = "%d kBs";

/* MOVES */
const MoveConfig clockMove      PROGMEM = { TITLE_FIX + 8, 72, -1 };
const MoveConfig weatherMove    PROGMEM = { TFT_FRAMEWDT, 74, -1 };
const MoveConfig weatherMoveVU  PROGMEM = { TFT_FRAMEWDT, 74, -1 };

#endif
