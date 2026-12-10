#include "ElegantOTA.h"

ElegantOTAClass::ElegantOTAClass(){}

void ElegantOTAClass::begin(ELEGANTOTA_WEBSERVER *server, const char * username, const char * password) {
  _server = server;
  this->setAuth(username, password);

  // determine chip family
  #ifdef ESP32
    String variantString = ARDUINO_VARIANT;
  #else
    String variantString = "esp8266";
  #endif

  if (variantString == "esp32s3") {
      this->ChipFamily = "ESP32-S3";
  } else if (variantString == "esp32c3") {
      this->ChipFamily = "ESP32-C3";
  } else if (variantString == "esp32s2") {
      this->ChipFamily = "ESP32-S2";
  } else if (variantString == "esp32c6") {
      this->ChipFamily = "ESP32-C6";
  } else if (variantString == "esp32h2") {
      this->ChipFamily = "ESP32-H2";
  } else if (variantString == "esp8266") {
      this->ChipFamily = "ESP8266";
  } else {
      this->ChipFamily = "ESP32";
  }

 #ifdef CORS_DEBUG
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET, POST, PUT");
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type");
 #endif
 
  _server->on("/update", HTTP_GET, [&](AsyncWebServerRequest *request){
      if(_authenticate && !request->authenticate(_username.c_str(), _password.c_str())){
        return request->requestAuthentication();
      }
      #if defined(ASYNCWEBSERVER_VERSION) && ASYNCWEBSERVER_VERSION_MAJOR > 2  // This means we are using recommended fork of AsyncWebServer
        AsyncWebServerResponse *response = request->beginResponse(200, "text/html", include_ElegantOTA_html_gz, include_ElegantOTA_html_gz_len);
      #else
        AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", include_ElegantOTA_html_gz, include_ElegantOTA_html_gz_len);
      #endif
      response->addHeader("Content-Encoding", "gzip");
      request->send(response);
  });
  
  _server->on("/getdeviceinfo", HTTP_GET, [&](AsyncWebServerRequest *request){
      if(_authenticate && !request->authenticate(_username.c_str(), _password.c_str())){
        return request->requestAuthentication();
      }
      AsyncResponseStream *response = request->beginResponseStream("application/json");
      response->addHeader("Cache-Control", "no-cache, no-store, must-revalidate");
      response->addHeader("Pragma", "no-cache");
      response->addHeader("Expires", "-1");

      JsonDocument doc;
      this->getDeviceInfo(doc);
      String ret("");
      ArduinoJson::serializeJson(doc, ret);

      response->print(ret);
      request->send(response);

  });
  
  _server->on("/ota/start", HTTP_GET, [&](AsyncWebServerRequest *request) {
      if (_authenticate && !request->authenticate(_username.c_str(), _password.c_str())) {
        return request->requestAuthentication();
      }

      // Get header x-ota-mode value, if present
      OTA_Mode mode = OTA_MODE_FIRMWARE;
      // Get mode from arg
      if (request->hasParam("mode")) {
        String argValue = request->getParam("mode")->value();
        if (argValue == "fs") {
          this->logf("OTA Mode: Filesystem");
          mode = OTA_MODE_FILESYSTEM;
        } else {
          this->logf("OTA Mode: Firmware");
          mode = OTA_MODE_FIRMWARE;
        }
        this->_currentOtaMode = mode;
      }

      // Get file MD5 hash from arg
      // Note: the hash is applied *after* Update.begin(), because newer
      // arduino-esp32 cores reset the target MD5 inside begin()
      String md5hash = "";
      if (request->hasParam("hash")) {
        md5hash = request->getParam("hash")->value();
        if (md5hash.length() != 32) {
          this->logf("ERROR: MD5 hash not valid: %s", md5hash.c_str());
          return request->send(400, "text/plain", "MD5 parameter invalid");
        }
        // The embedded web UI hands an ArrayBuffer to its md5 library, which
        // stringifies it to "[object ArrayBuffer]" and hashes 20 zero bytes.
        // It therefore always sends this constant, meaningless hash.
        // Ignore it so the upload is not rejected by the MD5 verification.
        if (md5hash.equalsIgnoreCase("441018525208457705bf09a8ee3c1093")) {
          md5hash = "";
        }
      }

      #if DEBUGMODE >= 1
        // Serial output must be active to see the callback serial prints
        Serial.setDebugOutput(true);
      #endif

      // Pre-OTA update callback
      if (preUpdateCallback != NULL) preUpdateCallback();

      // Start update process
      #if defined(ESP8266)
        uint32_t update_size = mode == OTA_MODE_FILESYSTEM ? ((size_t)FS_end - (size_t)FS_start) : ((ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000);
        if (mode == OTA_MODE_FILESYSTEM) {
          close_all_fs();
        }
        Update.runAsync(true);
        if (!Update.begin(update_size, mode == OTA_MODE_FILESYSTEM ? U_FS : U_FLASH)) {
          this->logf("Failed to start update process");
          // Save error to string
          StreamString str;
          Update.printError(str);
          _update_error_str = str.c_str();
          _update_error_str.concat("\n");
          this->logf(_update_error_str.c_str());
        } else if (md5hash.length()) {
          Update.setMD5(md5hash.c_str());
        }
      #elif defined(ESP32)  
        
        if (mode == OTA_MODE_FILESYSTEM && this->FsPartitionLabel != "") {
          // Newer arduino-esp32 cores ignore the partition label passed to
          // Update.begin() and would flash the first SPIFFS partition instead
          // of the requested one. Write the labelled partition directly.
          this->logf("Starting update on partition: %s", this->FsPartitionLabel.c_str());
          if (!this->startFsUpdate(md5hash)) {
            this->logf("Failed to start update process");
            this->logf(_update_error_str.c_str());
          }
        } else {
          this->_fs_direct = false;
          if (!Update.begin(UPDATE_SIZE_UNKNOWN, (mode == OTA_MODE_FILESYSTEM ? U_SPIFFS : U_FLASH))) {
            this->logf("Failed to start update process");
            // Save error to string
            StreamString str;
            Update.printError(str);
            _update_error_str = str.c_str();
            _update_error_str.concat("\n");
            this->logf(_update_error_str.c_str());
          } else if (md5hash.length()) {
            Update.setMD5(md5hash.c_str());
          }
        }
      #endif

      return request->send((this->hasUpdateError()) ? 400 : 200, "text/plain", (this->hasUpdateError()) ? _update_error_str.c_str() : "OK");
  });

  _server->on("/ota/upload", HTTP_POST, [&](AsyncWebServerRequest *request) {
        if(_authenticate && !request->authenticate(_username.c_str(), _password.c_str())){
          return request->requestAuthentication();
        }
        
        if (this->hasUpdateError()) {
          if (postUpdateCallback != NULL) postUpdateCallback(false);
        }

        AsyncWebServerResponse *response = request->beginResponse((this->hasUpdateError()) ? 400 : 200, "text/plain", (this->hasUpdateError()) ? _update_error_str.c_str() : "OK");
        response->addHeader("Connection", "close");
        response->addHeader("Access-Control-Allow-Origin", "*");
        request->send(response);

  }, [&](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
        //Upload handler chunks in data
        if(_authenticate){
            if(!request->authenticate(_username.c_str(), _password.c_str())){
                return request->requestAuthentication();
            }
        }

        if (!index) {
          // Reset progress size on first frame
          _current_progress_size = 0;
        }

        // Write chunked data to the free sketch space
        if(len){
            bool written;
            #if defined(ESP32)
              written = this->_fs_direct ? this->writeFsChunk(data, len) : (Update.write(data, len) == len);
            #else
              written = (Update.write(data, len) == len);
            #endif
            if (!written) {
                return request->send(400, "text/plain", "Failed to write chunked data to free space");
            }
            _current_progress_size += len;
            // Progress update callback
            if (progressUpdateCallback != NULL) progressUpdateCallback(_current_progress_size, request->contentLength());
        }
            
        if (final) { // if the final flag is set then this is the last frame of data
            bool endSuccess;
            #if defined(ESP32)
              endSuccess = this->_fs_direct ? this->endFsUpdate() : Update.end(true); //true to set the size to the current progress
            #else
              endSuccess = Update.end(true); //true to set the size to the current progress
            #endif
            if (postUpdateCallback != NULL) postUpdateCallback(endSuccess);
            if (!endSuccess) {
                #if defined(ESP32)
                if (!this->_fs_direct) {
                #endif
                  this->logf("Error Occurred. Error #%s: ", String(Update.getError()));
                  // Save error to string
                  StreamString str;
                  Update.printError(str);
                  _update_error_str = str.c_str();
                  _update_error_str.concat("\n");
                #if defined(ESP32)
                }
                #endif
                this->logf(_update_error_str.c_str());
            } else {
              this->logf("Update of %s complete", filename.c_str());
              // Set reboot flag now, no Restore needed
              if (_auto_reboot) {
                _reboot_request_millis = millis();
                 _reboot = true;
              }
            }

        } else {
            return;
        }
  });
}
void ElegantOTAClass::setFWVariant(String variant) {
  this->FWVariant = variant;
}

void ElegantOTAClass::setFWVersion(String version) {
  this->FWVersion = version;
}

void ElegantOTAClass::setID(String id) {
  this->id = id;
}

void ElegantOTAClass::setGitEnv(String owner, String repo, String branch) {
  this->setGitEnv(owner, repo, branch, 0);
}

void ElegantOTAClass::setGitEnv(String owner, String repo, String branch, uint16_t build) {
  this->gitOwner = owner;
  this->gitRepo = repo;
  this->gitBranch = branch;
  this->gitBuild = build;
}

void ElegantOTAClass::setTargetPartition(String FsPartitionLabel) {
  this->FsPartitionLabel = FsPartitionLabel;
}

bool ElegantOTAClass::hasUpdateError() {
  #if defined(ESP32)
    if (this->_fs_direct) return this->_fs_update_error;
  #endif
  return Update.hasError();
}

#if defined(ESP32)
bool ElegantOTAClass::startFsUpdate(const String& md5hash) {
  this->_fs_direct = true;
  this->_fs_update_error = false;
  this->_fs_buffer_len = 0;
  this->_fs_written = 0;
  this->_fs_target_md5 = md5hash;

  this->_fs_partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, this->FsPartitionLabel.c_str());
  if (!this->_fs_partition) {
    this->_update_error_str = "Partition '" + this->FsPartitionLabel + "' not found\n";
    this->_fs_update_error = true;
    return false;
  }

  if (!this->_fs_buffer) {
    this->_fs_buffer = (uint8_t*) malloc(SPI_FLASH_SEC_SIZE);
  }
  if (!this->_fs_buffer) {
    this->_update_error_str = "Could not allocate sector buffer\n";
    this->_fs_update_error = true;
    return false;
  }

  this->_fs_md5 = MD5Builder();
  this->_fs_md5.begin();
  return true;
}

bool ElegantOTAClass::writeFsChunk(uint8_t* data, size_t len) {
  if (this->_fs_update_error || !this->_fs_partition || !this->_fs_buffer) return false;

  while (len) {
    size_t space = SPI_FLASH_SEC_SIZE - this->_fs_buffer_len;
    size_t toCopy = (len < space) ? len : space;
    memcpy(this->_fs_buffer + this->_fs_buffer_len, data, toCopy);
    this->_fs_buffer_len += toCopy;
    data += toCopy;
    len -= toCopy;

    if (this->_fs_buffer_len == SPI_FLASH_SEC_SIZE) {
      if (!this->flushFsBuffer()) return false;
    }
  }
  return true;
}

bool ElegantOTAClass::flushFsBuffer() {
  if (this->_fs_buffer_len == 0) return true;

  if (this->_fs_written + this->_fs_buffer_len > this->_fs_partition->size) {
    this->_update_error_str = "Image too large for partition '" + this->FsPartitionLabel + "'\n";
    this->_fs_update_error = true;
    return false;
  }

  this->_fs_md5.add(this->_fs_buffer, this->_fs_buffer_len);

  // pad a partial (final) sector with 0xFF, matching the erased flash state
  if (this->_fs_buffer_len < SPI_FLASH_SEC_SIZE) {
    memset(this->_fs_buffer + this->_fs_buffer_len, 0xFF, SPI_FLASH_SEC_SIZE - this->_fs_buffer_len);
  }

  if (esp_partition_erase_range(this->_fs_partition, this->_fs_written, SPI_FLASH_SEC_SIZE) != ESP_OK) {
    this->_update_error_str = "Flash erase failed\n";
    this->_fs_update_error = true;
    return false;
  }
  if (esp_partition_write(this->_fs_partition, this->_fs_written, this->_fs_buffer, SPI_FLASH_SEC_SIZE) != ESP_OK) {
    this->_update_error_str = "Flash write failed\n";
    this->_fs_update_error = true;
    return false;
  }

  this->_fs_written += this->_fs_buffer_len;
  this->_fs_buffer_len = 0;
  return true;
}

bool ElegantOTAClass::endFsUpdate() {
  if (this->_fs_update_error) return false;

  if (!this->flushFsBuffer()) return false;

  this->_fs_md5.calculate();
  if (this->_fs_target_md5.length() == 32 && !this->_fs_target_md5.equalsIgnoreCase(this->_fs_md5.toString())) {
    this->_update_error_str = "MD5 mismatch: expected " + this->_fs_target_md5 + ", got " + this->_fs_md5.toString() + "\n";
    this->_fs_update_error = true;
    return false;
  }

  this->logf("Filesystem update on partition '%s' finished, %u bytes written", this->FsPartitionLabel.c_str(), this->_fs_written);
  return true;
}
#endif

void ElegantOTAClass::logf(const char* format, ...) {
  va_list args;
  va_start(args, format);
  char buffer[256];
  vsnprintf(buffer, sizeof(buffer), format, args);
  Serial.print("[ElegantOTA] ");
  Serial.println(buffer);
  va_end(args);
}

void ElegantOTAClass::getDeviceInfo(JsonDocument& doc) {
  JsonObject jsonRoot = doc.to<JsonObject>();
      
  jsonRoot["owner"] = this->gitOwner.c_str();
  jsonRoot["repository"] = this->gitRepo.c_str();
  jsonRoot["chipfamily"] = this->getChipFamily().c_str();
  jsonRoot["branch"] = this->gitBranch.c_str();
  jsonRoot["build"] = this->gitBuild;
  jsonRoot["FWVersion"] = this->FWVersion.c_str();
  jsonRoot["HwId"] = this->id.c_str();
  jsonRoot["FWVariant"] = this->FWVariant.c_str();

}

void ElegantOTAClass::setAuth(const char * username, const char * password){
  this->_username = username;
  this->_password = password;
  this->_authenticate = _username.length() && _password.length();
}

void ElegantOTAClass::clearAuth(){
  this->_authenticate = false;
}

void ElegantOTAClass::setAutoReboot(bool enable){
  this->_auto_reboot = enable;
}

void ElegantOTAClass::loop() {
  // Check if 2 seconds have passed since _reboot_request_millis was set
  if (this->_reboot && millis() - this->_reboot_request_millis > 2000) {
    this->logf("Rebooting...");
    #if defined(ESP8266) || defined(ESP32)
      ESP.restart();
    #elif defined(TARGET_RP2040)
      rp2040.reboot();
    #endif
    this->_reboot = false;
  }
}

void ElegantOTAClass::onStart(std::function<void()> callable){
    preUpdateCallback = callable;
}

void ElegantOTAClass::onProgress(std::function<void(size_t current, size_t final)> callable){
    progressUpdateCallback= callable;
}

void ElegantOTAClass::onEnd(std::function<void(bool success)> callable){
    postUpdateCallback = callable;
}

ElegantOTAClass ElegantOTA;
