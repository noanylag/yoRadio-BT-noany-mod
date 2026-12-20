#ifndef mytheme_h
#define mytheme_h

/*
 * Тема "6Е5С Magic Eye" для круглого дисплея GC9A01A
 * Формат цветов: R, G, B (0..255)
 */
#define ENABLE_THEME
#ifdef  ENABLE_THEME

/* --- Базовые цвета экрана --- */
#define COLOR_BACKGROUND        0,   0,   0     // Глубокий чёрный экран
#define COLOR_STATION_NAME      100, 255, 80    // Ярко-салатовый (название станции, как перехлёст 6Е5С)
#define COLOR_STATION_BG        0,   36,  8     // Тёмно-изумрудная подложка заголовка
#define COLOR_STATION_FILL      0,   36,  8     // Заливка заголовка
#define COLOR_SNG_TITLE_1       0,   255, 50    // Насыщенный изумрудный (исполнитель)
#define COLOR_SNG_TITLE_2       0,   170, 35    // Мягкий зелёный люминофор (название трека)
#define COLOR_WEATHER           0,   145, 30    // Приглушённый зелёный (погода)


/* --- Индикатор уровня (VU-метр на главном экране) --- */
#define COLOR_VU_MAX            165, 25,  15    // Приглушённый тёплый красный (цвет нити накала / перегрузки)
#define COLOR_VU_MID            0,   255, 50    // Основной ярко-изумрудный люминофор
#define COLOR_VU_MIN            0,   110, 20    // Спокойное тёмно-зелёное свечение


/* --- Часы, дата и служебные элементы --- */
#define COLOR_CLOCK             100, 255, 80    // Яркие изумрудно-салатовые цифры часов
#define COLOR_CLOCK_BG          0,   32,  6     // Тёмно-зелёный контур неактивных сегментов
#define COLOR_SECONDS           0,   185, 38    // Секунды
#define COLOR_DAY_OF_W          0,   200, 42    // День недели
#define COLOR_DATE              0,   145, 30    // Дата
#define COLOR_DIVIDER           0,   75,  15    // Тонкие разделительные линии (как траверсы лампы)

/* --- Прогресс-бар громкости, буфер и сеть --- */
#define COLOR_VOLBAR_OUT        0,   145, 30    // Рамка шкалы громкости
#define COLOR_VOLBAR_IN         0,   255, 50    // Заполнение шкалы громкости
#define COLOR_BUFFER            0,   110, 20    // Полоса аудиобуфера
#define COLOR_IP                0,   95,  18    // IP-адрес
#define COLOR_RSSI              0,   185, 38    // Уровень сигнала Wi-Fi
#define COLOR_BITRATE           0,   200, 42    // Битрейт и кодек
#define COLOR_VOLUME_VALUE      100, 255, 80    // Цифры громкости
#define COLOR_DIGITS            100, 255, 80    // Крупные цифры при регулировке

/* --- Плейлист --- */
#define COLOR_PL_CURRENT        0,   0,   0     // Чёрный текст выбранной станции (инверсия)
#define COLOR_PL_CURRENT_BG     0,   255, 50    // Яркая изумрудная полоса выделения
#define COLOR_PL_CURRENT_FILL   0,   255, 50
#define COLOR_PLAYLIST_0        0,   200, 42    // Ближние пункты списка
#define COLOR_PLAYLIST_1        0,   160, 32
#define COLOR_PLAYLIST_2        0,   120, 24
#define COLOR_PLAYLIST_3        0,   85,  16
#define COLOR_PLAYLIST_4        0,   50,  10    // Дальние пункты списка (затухание в темноту)

#endif // ENABLE_THEME
#endif
