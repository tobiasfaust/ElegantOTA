/**
_____ _                        _    ___ _____  _    
| ____| | ___  __ _  __ _ _ __ | |_ / _ \_   _|/ \   
|  _| | |/ _ \/ _` |/ _` | '_ \| __| | | || | / _ \  
| |___| |  __/ (_| | (_| | | | | |_| |_| || |/ ___ \ 
|_____|_|\___|\__, |\__,_|_| |_|\__|\___/ |_/_/   \_\
              |___/                                  
*/

/**
 * 
 * @name ElegantOTA
 * @author Ayush Sharma (ayush@softt.io)
 * @brief 
 * @version 3.0.0
 * @date 2023-08-30
 */

#ifndef ElegantOTA_h
#define ElegantOTA_h

#include "Arduino.h"
#include "stdlib_noniso.h"
#include "ArduinoJson.h"
#include <vector>
#include "LittleFS.h"
#include "elop.h"

#ifndef CORS_DEBUG
  #define CORS_DEBUG 0
#endif

#ifndef DEBUGMODE
  #define DEBUGMODE 0
#endif

#ifndef ELEGANTOTA_USE_ASYNC_WEBSERVER
  #define ELEGANTOTA_USE_ASYNC_WEBSERVER 0
#endif

#if ELEGANTOTA_USE_ASYNC_WEBSERVER != 0 && ELEGANTOTA_USE_ASYNC_WEBSERVER != 1
  #error "ELEGANTOTA_USE_ASYNC_WEBSERVER must be 0 or 1"
#endif

#if defined(ESP8266)
  #include <functional>
  #include "FS.h"
  #include "LittleFS.h"
  #include <Updater.h>
  #include "StreamString.h"
  #if ELEGANTOTA_USE_ASYNC_WEBSERVER
    #include "ESPAsyncTCP.h"
    #include "ESPAsyncWebServer.h"
    #define ELEGANTOTA_WEBSERVER AsyncWebServer
  #else
    #include <ESP8266WebServer.h>
    #define ELEGANTOTA_WEBSERVER ESP8266WebServer
  #endif
#elif defined(ESP32)
  #include <functional>
  #include "FS.h"
  #include "ElegantOTAUpdater.h"
  #if ELEGANTOTA_USE_ASYNC_WEBSERVER
    #include "AsyncTCP.h"
    #include "ESPAsyncWebServer.h"
    #define ELEGANTOTA_WEBSERVER AsyncWebServer
  #else
    #include <WebServer.h>
    #define ELEGANTOTA_WEBSERVER WebServer
  #endif
#endif

enum OTA_Mode {
    OTA_MODE_FIRMWARE = 0,
    OTA_MODE_FILESYSTEM = 1
};

class ElegantOTAClass{
  public:
    ElegantOTAClass();

    void begin(ELEGANTOTA_WEBSERVER *server, const char * username = "", const char * password = "");

    void setAuth(const char * username, const char * password);
    void clearAuth();
    void setAutoReboot(bool enable);
    void loop();

    void onStart(std::function<void()> callable);
    void onProgress(std::function<void(size_t current, size_t final)> callable);
    void onEnd(std::function<void(bool success)> callable);
    
    /**
     * @brief set some git environemnts, neseccary for selecting right versions file for OAT
     * 
     * @param owner set the git Ownername of Repository
     * @param repo set the git Repository name
     * @param branch set the current git branch name
     * @param FWVersion set the current Firmware version
     * @param FWVariant set the current Firmware variant
     */
    void setGitEnv(String owner, String repo, String branch);
    void setGitEnv(String owner, String repo, String branch, uint16_t build);
    void setFWVersion(String version);
    void setFWVariant(String variant);
    void setID(String id);
    
    /**
     * @brief Set the target partition for filesystem OTA updates on ESP32
     * @param partition The partition label (must match partitions.csv)
     * @note IMPORTANT: Must be called BEFORE begin() on ESP32!
     */
    void setTargetPartition(String FsPartitionLabel);

  private:
    #if ELEGANTOTA_USE_ASYNC_WEBSERVER
      ELEGANTOTA_WEBSERVER *_server;
    #endif

    bool      _authenticate;
    String    _username;
    String    _password;
    String    ChipFamily;
    String    gitOwner;
    String    gitRepo;
    String    gitBranch;
    uint16_t  gitBuild;
    String    FWVersion;
    String    FWVariant;
    String    id;
    String    FsPartitionLabel = "";  // Default partition
    OTA_Mode   _currentOtaMode = OTA_MODE_FIRMWARE;

    bool _auto_reboot = true;
    bool _reboot = false;
    unsigned long _reboot_request_millis = 0;

    String _update_error_str = "";
    unsigned long _current_progress_size;
    bool _combinedFirmwareUpload = false;
    bool _completeCombinedFilesystem = false;
    bool _uploadFinished = false;
    bool _uploadFailed = false;
    bool _endCallbackCalled = false;
    String _pendingFilesystemHash = "";

    std::function<void()> preUpdateCallback = NULL;
    std::function<void(size_t current, size_t final)> progressUpdateCallback = NULL;
    std::function<void(bool success)> postUpdateCallback = NULL;

    #if defined(ESP32)
      // Self-contained OTA updater (firmware via esp_ota API, filesystem via
      // esp_partition API). Replaces the Arduino Update class on ESP32, whose
      // newer cores ignore the partition label and would always flash the
      // first SPIFFS partition instead of the requested one.
      Updater _updater;
    #endif

    /**
     * @brief Check whether the currently active update (firmware or direct filesystem) has failed
     */
    bool hasUpdateError();
    void initialize(const char *username, const char *password);
    int startUpdate(const String& mode, bool hasMode, String md5hash, bool hasHash,
                    const String& combined, const String& filesystemHash);
    bool writeUpdate(uint8_t *data, size_t len, size_t total);
    bool finishUpdate(const String& filename);
    bool uploadFailed();

    /*
    * @brief get the device info as json document
    * @param doc the json document to store the device info
    */
    void getDeviceInfo(JsonDocument& doc);

    /**
     * @brief get the chip family of the current device
     * @return the chip family
     */
    const String& getChipFamily() {return ChipFamily;}
    
    /**
    * @brief Wrapper function for logging like Serial.printf
    * @param format the format string
    * @param ... the arguments
    */
    void logf(const char* format, ...);

    
};

extern ElegantOTAClass ElegantOTA;

#endif
