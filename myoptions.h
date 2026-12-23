

#ifndef myoptions_h
#define myoptions_h


#define USE_BUILTIN_LED false
#define LED_BUILTIN_S3  17
#define LED_INVERT false

/* Bluetooth audio module control (jradio-bt UART bridge) */
#define BLUETOOTH_ENABLED       true
#define BT_UART_TX              38      /* Подключается к RX2 33-wrower(GPIO 16) на ESP32-WROOM */
#define BT_UART_RX              18      /* 18or3 Подключается к TX2 32-wrower(GPIO 17) на ESP32-WROOM */
#define BT_UART_BAUD            921600

/* Отключаем старое пиновое управление от мода Maleksm */
#define BLUETOOTH_PIN           255
#define BLUETOOTH_ACTIVITY_PIN  255




//#define LED_BUILTIN_S3    21        /* S3-onboard RGB led pin */
//#define USE_BUILTIN_LED   false     /* Use S3-onboard RGB led */
//#define DSP_INVERT_TITLE  false     /*  Инверсные цвета названия станции (заголовок дисплея). По умолчанию "true"  */
//#define EXT_WEATHER       false     /*  Расширенная погода. По умолчанию "true"  */
//#define CLOCKFONT_MONO    false     /* Откл/Вкл моношрифтов для часов TFT дисплеев. По умолчанию "true"  */
//#define RSSI_DIGIT        true      /* Графический/цифровой значок Wi-Fi. (false - лесенка, true - цифирьки) */
#define BITRATE_FULL      true     /* Значек битрейта. По умолчанию "true" */ 
#define L10N_LANGUAGE RU    /*  Language (EN, RU). More info in yoRadio/locale/displayL10n_(en|ru).h*/

/* Display */
//#define DSP_MODEL    DSP_ST7735  /* Select ST7735*/
//#define DTYPE     INITR_GREENTAB  /*  ST7735 display submodel. По умолчанию "INITR_BLACKTAB" */
//#define DSP_MODEL    DSP_ILI9341 /* Select ILI9341*/
//#define DSP_MODEL   DSP_ST7789  /* Select ST7789*/
//#define DSP_MODEL   DSP_ST7789_76  /* Select ST7789x76 */
//#define DSP_MODEL   DSP_ST7789_170  /* Select ST7789x170*/
//#define DSP_MODEL    DSP_ILI9488 /* Select ILI9488*/
//#define DSP_MODEL    DSP_ST7796 /* Select ILI9486*/
//#define DSP_MODEL    DSP_SSD1306x32    /* Select SSD1306-128х32*/
//#define DSP_MODEL    DSP_SH1106    /* Select SH1106-128х64*/
#define DSP_MODEL          DSP_GC9A01A
//#define DSP_MODEL   DSP_NV3007_142  /* Select NV3007 428x142 */
/* **************************************** */

/* TFT */
#define TFT_CS         8 //9    /* (FSPI CS0)        can be CS pin ( ) */
#define TFT_RST        10 //8    /* SPI RST pin. (-1 if connect to EN) */
#define TFT_DC          9 //10    /* (FSPI HD)         can be DC, RS */
#define BRIGHTNESS_PIN  7    /* (FSPI WP)    can be BLK, BL - Pin for brightness (output 0 - 3v3) */
//#define DEF_SPI_FREQ        80000000UL
#define DEF_SPI_FREQ        40000000UL


					/* Connect TFT_MOSI  to pin  11     (FSPI D)      can be SDA, DIN, SDI */
					/* Connect TFT_SCLK  to pin  12     (FSPI CLK)   can be SCL, SCK, CLK */
/* **************************************** */

/*  I2S DAC    */   /*  Set a pin to 255 or -1 to disable it  */
#define I2S_DOUT      2   /*  = DIN connection. Should be set to 255 or -1 if the board is not used    (1)*/
#define I2S_BCLK     1    /*  = BCLK Bit clock. Set to 255 or -1 if not used   (14)*/
#define I2S_LRC      3    /*  = WSEL Left Right Clock. Set to 255 or -1 if not used    (2)*/
//#define I2S_MCLK     14    /* = MCLK For MC4344 pin 0, 1 or 3    (3)*/

/* **************************************** */

/*  VS1053 PINS */
#define VS1053_CS     255    /*  XCS pin. Should be set to 255 if the board is not used */
//#define VS1053_DCS    18   /*             = XDCS pin.  */
//#define VS1053_DREQ   16   /*             = DREQ pin.  */
//#define VS1053_RST    -1   /* Set to -1 if connected to Esp EN pin, or any other = XRESET pin. */
					/* Connect VS1053 MOSI to  11   (FSPI D)     = SI pin.  */
					/* Connect VS1053 MISO to  13   (FSPI Q)     = MISO pin. */
					/* Connect VS1053 SCK to   12   (FSPI CLK)   = SCK pin. */
/* **************************************** */

/*  BUTTONS  */
//#define BTN_LEFT    4    /*  VolDown, Prev */
//#define BTN_CENTER  6    /*  Play, Stop, Show playlist */
//#define BTN_RIGHT   5    /*  VolUp, Next */
//#define BTN_UP      255   /*  Prev, Move Up */
//#define BTN_DOWN    255   /*  Next, Move Down */
//#define BTN_INTERNALPULLUP    false    /*  Enable the weak pull up resistors. По умолчанию "true" */
//#define BTN_LONGPRESS_LOOP_DELAY  200   /*  Delay between calling DuringLongPress event . По умолчанию "200" */
//#define BTN_CLICK_TICKS     300   /*  Event Timing https://github.com/mathertel/OneButton#event-timing По умолчанию "300" */
//#define BTN_PRESS_TICKS     500   /*  Event Timing https://github.com/mathertel/OneButton#event-timing По умолчанию "500" */
/* **************************************** */

/*  ENCODERs  */
#define ENC_BTNL              4       /*  Левое вращение энкодера (S1, DT)*/
#define ENC_BTNR              5       /*  Правое вращение энкодера (S2, CLK) */
#define ENC_BTNB              6       /*  Кнопка энкодера (Key, SW)*/
//#define ENC2_BTNL             4       /*  Левое вращение энкодера-2 (S1, DT)*/
//#define ENC2_BTNR             5       /*  Правое вращение энкодера-2 (S2, CLK) */
//#define ENC2_BTNB             6       /*  Кнопка энкодера-2 (Key, SW)*/
//#define ENC_INTERNALPULLUP    false    /*  Enable the weak pull up resistors. По умолчанию "true"  */
#define ENC2_INTERNALPULLUP   false    /*  Enable the weak pull up resistors. По умолчанию "true"  */

/*  SDCARD  */
#define SDC_CS          45      /* SDCARD CS pin */
					// Connect SDC_MOSI to  40  /* On board can be D1 pin */
					// Connect SDC_SCK to   41   /* On board can be CLK pin */
					// Connect SDC_MISO to  42  /* On board can be D0 pin */
#define SD_SPIPINS  41, 42, 40    /* SCK, MISO, MOSI */
#define SDSPISPEED  25000000      /* Lower SPI clock for reliable SD writes on custom wiring */
/* **************************************** */

/*  Other settings.  */
#define MUTE_BT_DELAY 5   /* Задержка переключения MUTE_PIN при входе в Bluetooth, сек (0-60) */
#define MUTE_PIN    15           /*  MUTE Pin  (Pin2 - можно совместно использовать с диодом на devboard) */
//#define MUTE_VAL    LOW     /*  Write this to MUTE_PIN when player is stopped. По умолчанию "HIGH" */
/*  POWER output and optional momentary button. Set GPIOs here; 255 disables them. */
#define POWER_PIN               255     /* GPIO to control external power/standby */
#define POWER_ACTIVE_LEVEL      HIGH    /* Output level when power is enabled */
#define POWER_DEFAULT_ON        false   /* Initial logical state after boot */
#define POWER_BUTTON_PIN        255     /* Optional short-press toggle button */
#define POWER_BUTTON_ACTIVE_LOW true
#define POWER_BUTTON_PULLUP     true
#define SD_SEEK_STEP_SECONDS    10      /* IR and web seek step */
#define PLAYER_FORCE_MONO true   /*  mono option on boot - false stereo, true mono. По умолчанию "false" */
//#define I2S_INTERNAL  false /*  If true - use esp32 internal DAC. По умолчанию "false" */
#define ROTATE_90 true     /*  Optional 90 degree rotation for square displays. По умолчанию "false"*/
//#define HIDE_VOLPAGE       /* Скрыть страницу "Громкость", ориентируемся по прогрессбару. (МОД nva_lw и Maleksm)  */
//#define USE_VOLUME_SCREEN true  // true - использовать экран громкости (VOL), false - сразу возвращаться в PLAYER
//#define HIDE_DATE            /* Скрыть дату. (МОД nva_lw и Maleksm)  */
//#define BOOMBOX_STYLE 1        /*  Разные варианты "показометра" VUmetr. Столбик, если 0 или закоментировать. 1 = включено, 0 = выключено. */
//#define WAKE_PIN              255

//#define DOWN_LEVEL           2      /* lowest level brightness (from 0 to 255, default "2"). (МОД Maleksm) */
//#define DOWN_INTERVAL        60     /* interval for BacklightDown in sec (60 sec = 1 min, default "60"). (МОД Maleksm) */
/* ***************************************** */

/*  Аккумулятор */
#define BATTERY_OFF         /*  Выключить показатель уровня заряда и напряжения аккумулятора */
//#define HIDE_VOLT             /*  Скрыть только показатель напряжения аккумулятора */
//#define ADC_PIN     1          /*  (или GPIO2) для считывания с делителя напряжения аккумулятора. По умолчанию GPIO1.  */
//#define R1               47      /*  Номинал резистора, подключенного к плюсу батареи, в КОм или Ом. По умолчанию 50.  */
//#define R2               98.9      /*  Номинал резистора, подключенного к минусу, в КОм  или Ом. По умолчанию 100. */
//#define DELTA_BAT       -0.04   /*  Величина коррекции показаний напряжения батареи в вольтах */
/* *********** ****************************** */
//#define GRND_HEIGHT     231     /* (231 м) Высота местности над уровнем моря в метрах для поправки в давление */

/*  IR control  */
#define IR_PIN               13
#define IR_TIMEOUT        25              /*  see kTimeout description in IRremoteESP8266 example */
                   /*  https://github.com/crankyoldgit/IRremoteESP8266/blob/master/examples/IRrecvDumpV2/IRrecvDumpV2.ino */
/******************************************/

/*  RTC control  */
//#define RTC_MODULE    DS3231  /* или DS1307  */
//#define RTC_SDA       17    /* 47 */
//#define RTC_SCL       18    /* 48 */
/* **************************************** */



#define BOOMBOX_STYLE 1 // 1 = включено, 0 = выключено
 //#define HIDE_VOLBAR

#endif
