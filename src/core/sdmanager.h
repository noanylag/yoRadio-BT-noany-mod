#ifndef sdmanager_h
#define sdmanager_h

class SDManager : public SDFS {
  public:
    bool ready;
    void setUSBMode(bool enabled);
    void loopHost();
    File open(const char *path, const char *mode = FILE_READ, const bool create = false);
    bool exists(const char *path);
    bool remove(const char *path);
    bool rename(const char *pathFrom, const char *pathTo);
    bool mkdir(const char *path);
    bool rmdir(const char *path);
  public:
    SDManager(FSImplPtr impl) : SDFS(impl) {}
    bool start(uint8_t maxAttempts = 4);
    void stop();
    bool cardPresent();
    void listSD(File &plSDfile, File &plSDindex, const char * dirname, uint8_t levels);
    bool indexSDPlaylists();
    uint16_t playlistCount();
  private:
    uint32_t _sdFCount;
  private:
    bool _checkNoMedia(const char* path);
    bool _endsWith (const char* base, const char* str);
    bool _ignoredDirectory(const char* path);
    uint16_t _createPlaylist(uint8_t playlistId, const char* path, uint8_t levels);
    void _writePlaylistEntry(File& list, File& index, const char* name, uint16_t count, uint8_t playlistId);
};

extern SDManager sdman;
#if defined(SD_SPIPINS) || SD_HSPI
extern SPIClass  SDSPI;
#endif
#endif
