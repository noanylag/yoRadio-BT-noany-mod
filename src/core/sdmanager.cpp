#include "options.h"
#if SDC_CS!=255 || defined(USE_USB_HOST)
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <strings.h>
#include "vfs_api.h"
#include "sd_diskio.h"
#if defined(USE_USB_HOST)
#include <USBHost.h>
#include <USBHostMSC.h>
#include <USBMSCFS.h>
#endif
//#define USE_SD
#include "config.h"
#include "sdmanager.h"
#include "display.h"
#include "player.h"

#if defined(SD_SPIPINS) || SD_HSPI
SPIClass  SDSPI(HSPI);
#define SDREALSPI SDSPI
#else
  #define SDREALSPI SPI
#endif

#ifndef SDSPISPEED
  #define SDSPISPEED 20000000
#endif

SDManager sdman(FSImplPtr(new VFSImpl()));

static bool s_usbMode = false;
static bool s_activeUsb = false;
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
USBMSCFSClass USBFlashFS;
#endif

void SDManager::setUSBMode(bool enabled){
  s_usbMode = enabled;
  s_activeUsb = false;
  ready = false;
}

void SDManager::loopHost(){
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
  USBHost.task();
  if(s_usbMode){
    if(s_activeUsb && !USBHostMSC.mounted()){
      USBFlashFS.end();
      s_activeUsb = false;
      ready = false;
      if(SDC_CS != 255){
        ready = begin(SDC_CS, SDREALSPI, SDSPISPEED);
      }
      if(ready && config.getMode() == PM_SDCARD){
        player.sendCommand({PR_STOP, 0});
        config.initSDPlaylist(false);
        config.initPlaylistMode();
        player.sendCommand({PR_PLAY, config.lastStation()});
      }
    }else if(!s_activeUsb && USBHostMSC.mounted()){
      if(SDC_CS != 255) end();
      if(USBFlashFS.begin("/usb", 10, false)){
        s_activeUsb = true;
        ready = true;
        if(config.getMode() == PM_SDCARD){
          player.sendCommand({PR_STOP, 0});
          config.initSDPlaylist(false);
          config.initPlaylistMode();
          player.sendCommand({PR_PLAY, config.lastStation()});
        }
      }
    }
  }
#endif
}

File SDManager::open(const char *path, const char *mode, const bool create){
  if(s_activeUsb){
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
    return USBFlashFS.open(path, mode, create);
#endif
  }
  return SDFS::open(path, mode, create);
}

bool SDManager::exists(const char *path){
  if(s_activeUsb){
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
    return USBFlashFS.exists(path);
#endif
  }
  return SDFS::exists(path);
}

bool SDManager::remove(const char *path){
  if(s_activeUsb){
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
    return USBFlashFS.remove(path);
#endif
  }
  return SDFS::remove(path);
}

bool SDManager::rename(const char *pathFrom, const char *pathTo){
  if(s_activeUsb){
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
    return USBFlashFS.rename(pathFrom, pathTo);
#endif
  }
  return SDFS::rename(pathFrom, pathTo);
}

bool SDManager::mkdir(const char *path){
  if(s_activeUsb){
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
    return USBFlashFS.mkdir(path);
#endif
  }
  return SDFS::mkdir(path);
}

bool SDManager::rmdir(const char *path){
  if(s_activeUsb){
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
    return USBFlashFS.rmdir(path);
#endif
  }
  return SDFS::rmdir(path);
}

bool SDManager::start(uint8_t maxAttempts){
  if(s_usbMode){
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
    if(!USBHost.started() && !USBHost.begin()) return false;
    USBHost.task();
    if(USBHostMSC.mounted() && USBFlashFS.begin("/usb", 10, false)){
      s_activeUsb = true;
      ready = true;
      return true;
    }
#endif
  }
  s_activeUsb = false;
  if(SDC_CS == 255) return false;
  for(uint8_t attempt = 0; attempt < maxAttempts; ++attempt){
    ready = begin(SDC_CS, SDREALSPI, SDSPISPEED);
    if(ready) return true;
    if(attempt + 1 < maxAttempts){
      const uint8_t retryDelay = attempt == 0 ? 10 : attempt == 1 ? 20 : 50;
      vTaskDelay(pdMS_TO_TICKS(retryDelay));
    }
  }
  return false;
}

void SDManager::stop(){
  if(s_activeUsb){
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
    USBFlashFS.end();
#endif
    s_activeUsb = false;
    ready = false;
    return;
  }
  end();
  ready = false;
}
#include "diskio_impl.h"
bool SDManager::cardPresent() {
  if(s_activeUsb){
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED && defined(CFG_TUH_MSC) && CFG_TUH_MSC
    return ready && USBHostMSC.mounted();
#else
    return false;
#endif
  }
  if(!ready) return false;
  if(sectorSize()<1) {
    return false;
  }
  uint8_t buff[sectorSize()] = { 0 };
  bool bread = readRAW(buff, 1);
  if(sectorSize()>0 && !bread) return false;
  return bread;
}

bool SDManager::_checkNoMedia(const char* path){
  if (path[strlen(path) - 1] == '/')
    snprintf(config.tmpBuf, sizeof(config.tmpBuf), "%s%s", path, ".nomedia");
  else
    snprintf(config.tmpBuf, sizeof(config.tmpBuf), "%s/%s", path, ".nomedia");
  bool nm = exists(config.tmpBuf);
  return nm;
}

bool SDManager::_endsWith (const char* base, const char* str) {
  size_t baseLength = strlen(base);
  size_t suffixLength = strlen(str);
  return baseLength >= suffixLength &&
         strcasecmp(base + baseLength - suffixLength, str) == 0;
}

bool SDManager::_ignoredDirectory(const char* path) {
  char normalized[BUFLEN];
  strlcpy(normalized, path, sizeof(normalized));
  size_t length = strlen(normalized);
  while (length > 1 && normalized[length - 1] == '/') normalized[--length] = '\0';
  const char* name = strrchr(normalized, '/');
  name = name ? name + 1 : normalized;
  return name[0] == '.' ||
         (length == sizeof("/data") - 1 && strcasecmp(normalized, "/data") == 0) ||
         strcasecmp(name, "System Volume Information") == 0;
}

void SDManager::listSD(File &plSDfile, File &plSDindex, const char* dirname, uint8_t levels) {
    File root = open(dirname);
    if (!root) {
        Serial.println("##[ERROR]#\tFailed to open directory");
        return;
    }
    if (!root.isDirectory()) {
        Serial.println("##[ERROR]#\tNot a directory");
        return;
    }

    uint32_t pos = 0;
           while (true) {
      vTaskDelay(pdMS_TO_TICKS(2));
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED
      if (s_usbMode) USBHost.task();
#endif
      yield();


        bool isDir;
        String fileName = root.getNextFileName(&isDir);
        if (fileName.isEmpty()) break;
    char filePath[BUFLEN];
    if (fileName.length() >= sizeof(filePath)) continue;
    strlcpy(filePath, fileName.c_str(), sizeof(filePath));
    const char* separator = strrchr(filePath, '/');
    const char* fn = separator ? separator + 1 : filePath;
        if (isDir) {
        if (levels && !_ignoredDirectory(filePath) && !_checkNoMedia(filePath)) {
                listSD(plSDfile, plSDindex, filePath, levels - 1);
            }
        } else {
        if (_endsWith(fn, ".mp3") || _endsWith(fn, ".m4a") || _endsWith(fn, ".aac") ||
                _endsWith(fn, ".wav") || _endsWith(fn, ".flac")) {
                pos = plSDfile.position();
                plSDfile.printf("%s\t%s\t0\n", fn, filePath);
                plSDindex.write((uint8_t*)&pos, 4);
                Serial.print(".");
                if(display.mode()==SDCHANGE) display.putRequest(SDFILEINDEX, _sdFCount+1);
                _sdFCount++;
                if (_sdFCount % 64 == 0) Serial.println();
            }
        }
    }
    root.close();
}

uint16_t SDManager::_createPlaylist(uint8_t playlistId, const char* path, uint8_t levels) {
  char playlistPath[40];
  char indexPath[40];
  snprintf(playlistPath, sizeof(playlistPath), SD_PLAYLISTS_DIR "/pl_%u.csv", playlistId);
  snprintf(indexPath, sizeof(indexPath), SD_PLAYLISTS_DIR "/pl_%u.idx", playlistId);
  if (exists(playlistPath)) remove(playlistPath);
  if (exists(indexPath)) remove(indexPath);

  File playlist = open(playlistPath, "w", true);
  if (!playlist) {
    Serial.printf("##[ERROR]#\tCannot create %s\n", playlistPath);
    return 0;
  }
  File index = open(indexPath, "w", true);
  if (!index) {
    playlist.close();
    remove(playlistPath);
    Serial.printf("##[ERROR]#\tCannot create %s\n", indexPath);
    return 0;
  }

  _sdFCount = 0;
  listSD(playlist, index, path, levels);
  index.flush();
  const uint16_t count = index.size() / sizeof(uint32_t);
  index.close();
  playlist.flush();
  playlist.close();
  return count;
}

void SDManager::_writePlaylistEntry(File& list, File& index, const char* name,
                                    uint16_t count, uint8_t playlistId) {
  uint32_t offset = list.position();
  list.printf("%s (%u)\tpl_%u.csv\t0\n", name, count, playlistId);
  index.write((const uint8_t*)&offset, sizeof(offset));
}

bool SDManager::indexSDPlaylists() {
  if (!exists("/data") && !mkdir("/data")) {
    Serial.println("##[ERROR]#\tCannot create /data");
    return false;
  }
  if (!exists(SD_PLAYLISTS_DIR) && !mkdir(SD_PLAYLISTS_DIR)) {
    Serial.println("##[ERROR]#\tCannot create SD playlist directory");
    return false;
  }

  File list = open(SD_PLAYLISTS_LIST, "w", true);
  File listIndex = open(SD_PLAYLISTS_INDEX, "w", true);
  if (!list || !listIndex) {
    if (list) list.close();
    if (listIndex) listIndex.close();
    Serial.println("##[ERROR]#\tCannot create SD playlist registry");
    return false;
  }

  uint16_t count = _createPlaylist(0, "/", SD_MAX_LEVELS);
  _writePlaylistEntry(list, listIndex, "GLOBAL", count, 0);

  uint16_t nextPlaylistId = 1;
  const uint16_t rootCount = _createPlaylist((uint8_t)nextPlaylistId, "/", 0);
  if (rootCount > 0) {
    _writePlaylistEntry(list, listIndex, "ROOT", rootCount, (uint8_t)nextPlaylistId++);
  } else {
    char emptyPath[40];
    snprintf(emptyPath, sizeof(emptyPath), SD_PLAYLISTS_DIR "/pl_%u.csv", nextPlaylistId);
    if (exists(emptyPath)) remove(emptyPath);
    snprintf(emptyPath, sizeof(emptyPath), SD_PLAYLISTS_DIR "/pl_%u.idx", nextPlaylistId);
    if (exists(emptyPath)) remove(emptyPath);
  }

  File root = open("/");
  if (!root || !root.isDirectory()) {
    if (root) root.close();
    list.close();
    listIndex.close();
    return false;
  }
    while (true) {
    vTaskDelay(pdMS_TO_TICKS(2));
#if defined(USE_USB_HOST) && defined(CFG_TUH_ENABLED) && CFG_TUH_ENABLED
    if (s_usbMode) USBHost.task();
#endif
    player.loop();

    bool isDir = false;
    String folderPath = root.getNextFileName(&isDir);
    if (folderPath.isEmpty()) break;
    if (!isDir || _ignoredDirectory(folderPath.c_str()) || _checkNoMedia(folderPath.c_str())) continue;
    if (nextPlaylistId > UINT8_MAX) {
      Serial.println("##[ERROR]#\tSD playlist limit reached (255)");
      break;
    }

    const uint16_t folderCount = _createPlaylist((uint8_t)nextPlaylistId,
                                                  folderPath.c_str(), SD_MAX_LEVELS);
    if (folderCount == 0) {
      char emptyPath[40];
      snprintf(emptyPath, sizeof(emptyPath), SD_PLAYLISTS_DIR "/pl_%u.csv", nextPlaylistId);
      if (exists(emptyPath)) remove(emptyPath);
      snprintf(emptyPath, sizeof(emptyPath), SD_PLAYLISTS_DIR "/pl_%u.idx", nextPlaylistId);
      if (exists(emptyPath)) remove(emptyPath);
      continue;
    }

    const char* folderName = strrchr(folderPath.c_str(), '/');
    folderName = folderName ? folderName + 1 : folderPath.c_str();
    _writePlaylistEntry(list, listIndex, folderName, folderCount, (uint8_t)nextPlaylistId);
    ++nextPlaylistId;
  }
  root.close();

  list.flush();
  listIndex.flush();
  const bool indexed = listIndex.size() > 0;
  listIndex.close();
  list.close();
  Serial.printf("\n##[INFO]#\tIndexed %u SD playlists\n", playlistCount());
  return indexed;
}

uint16_t SDManager::playlistCount() {
  if (!exists(SD_PLAYLISTS_INDEX)) return 0;
  File index = open(SD_PLAYLISTS_INDEX, "r");
  if (!index) return 0;
  uint16_t count = index.size() / sizeof(uint32_t);
  index.close();
  return count;
}
#endif

