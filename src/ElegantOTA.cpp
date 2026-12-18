#include "ElegantOTA.h"

ElegantOTAClass::ElegantOTAClass(){}

void ElegantOTAClass::initialize(const char *username, const char *password) {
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
}

#if ELEGANTOTA_USE_ASYNC_WEBSERVER
void ElegantOTAClass::begin(ELEGANTOTA_WEBSERVER *server, const char * username, const char * password) {
  _server = server;
  this->initialize(username, password);
 #ifdef CORS_DEBUG
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET, POST, PUT");
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type");
 #endif
 
  _server->on("/update", AsyncWebRequestMethod::HTTP_GET, [&](AsyncWebServerRequest *request){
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
  
  _server->on("/getdeviceinfo", AsyncWebRequestMethod::HTTP_GET, [&](AsyncWebServerRequest *request){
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
  
  _server->on("/ota/start", AsyncWebRequestMethod::HTTP_GET, [&](AsyncWebServerRequest *request) {
      if (_authenticate && !request->authenticate(_username.c_str(), _password.c_str())) {
        return request->requestAuthentication();
      }
      String mode = request->hasParam("mode") ? request->getParam("mode")->value() : "";
      String hash = request->hasParam("hash") ? request->getParam("hash")->value() : "";
      String combined = request->hasParam("combined") ? request->getParam("combined")->value() : "";
      String filesystemHash = request->hasParam("filesystemHash") ? request->getParam("filesystemHash")->value() : "";
      int status = this->startUpdate(mode, request->hasParam("mode"), hash, request->hasParam("hash"),
                                     combined, filesystemHash);
      return request->send(status, "text/plain", status == 200 ? "OK" : _update_error_str.c_str());
  });

  _server->on("/ota/upload", AsyncWebRequestMethod::HTTP_POST, [&](AsyncWebServerRequest *request) {
        if(_authenticate && !request->authenticate(_username.c_str(), _password.c_str())){
          return request->requestAuthentication();
        }
        
        bool uploadFailed = this->uploadFailed();
        if (uploadFailed && !_endCallbackCalled) {
          if (postUpdateCallback != NULL) postUpdateCallback(false);
          _endCallbackCalled = true;
        }

        AsyncWebServerResponse *response = request->beginResponse(uploadFailed ? 400 : 200, "text/plain", uploadFailed ? _update_error_str.c_str() : "OK");
        response->addHeader("Connection", "close");
        response->addHeader("Access-Control-Allow-Origin", "*");
        this->_uploadFinished = false;
        request->send(response);

  }, [&](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
        //Upload handler chunks in data
        if(_authenticate){
            if(!request->authenticate(_username.c_str(), _password.c_str())){
                return request->requestAuthentication();
            }
        }

        if (!index) _current_progress_size = 0;
        if (len && !this->writeUpdate(data, len, request->contentLength())) {
          return request->send(400, "text/plain", _update_error_str.c_str());
        }
        if (final) this->finishUpdate(filename);
  });
}
#else
void ElegantOTAClass::begin(ELEGANTOTA_WEBSERVER *server, const char *username, const char *password) {
  this->initialize(username, password);

  server->on("/update", ::HTTP_GET, [this, server]() {
    if (_authenticate && !server->authenticate(_username.c_str(), _password.c_str())) {
      return server->requestAuthentication();
    }
    server->sendHeader("Content-Encoding", "gzip");
    server->send_P(200, "text/html", reinterpret_cast<const char*>(include_ElegantOTA_html_gz), include_ElegantOTA_html_gz_len);
  });

  server->on("/getdeviceinfo", ::HTTP_GET, [this, server]() {
    if (_authenticate && !server->authenticate(_username.c_str(), _password.c_str())) {
      return server->requestAuthentication();
    }
    JsonDocument doc;
    this->getDeviceInfo(doc);
    String body;
    ArduinoJson::serializeJson(doc, body);
    server->sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
    server->sendHeader("Pragma", "no-cache");
    server->sendHeader("Expires", "-1");
    server->send(200, "application/json", body);
  });

  server->on("/ota/start", ::HTTP_GET, [this, server]() {
    if (_authenticate && !server->authenticate(_username.c_str(), _password.c_str())) {
      return server->requestAuthentication();
    }
    int status = this->startUpdate(server->arg("mode"), server->hasArg("mode"),
                                   server->arg("hash"), server->hasArg("hash"),
                                   server->arg("combined"), server->arg("filesystemHash"));
    server->send(status, "text/plain", status == 200 ? String("OK") : _update_error_str);
  });

  server->on("/ota/upload", ::HTTP_POST, [this, server]() {
    if (_authenticate && !server->authenticate(_username.c_str(), _password.c_str())) {
      return server->requestAuthentication();
    }
    bool failed = this->uploadFailed();
    if (failed && !_endCallbackCalled) {
      if (postUpdateCallback != NULL) postUpdateCallback(false);
      _endCallbackCalled = true;
    }
    server->sendHeader("Connection", "close");
    server->sendHeader("Access-Control-Allow-Origin", "*");
    server->send(failed ? 400 : 200, "text/plain", failed ? _update_error_str : String("OK"));
    _uploadFinished = false;
  }, [this, server]() {
    if (_authenticate && !server->authenticate(_username.c_str(), _password.c_str())) return;
    HTTPUpload& upload = server->upload();
    if (upload.status == UPLOAD_FILE_START) {
      _current_progress_size = 0;
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      #if defined(ESP8266)
        size_t total = upload.contentLength;
      #else
        size_t total = server->clientContentLength();
      #endif
      if (!_uploadFailed) this->writeUpdate(upload.buf, upload.currentSize, total);
    } else if (upload.status == UPLOAD_FILE_END) {
      if (!_uploadFailed) this->finishUpdate(upload.filename);
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
      _uploadFailed = true;
      _update_error_str = "Upload was interrupted";
    }
  });
}
#endif

int ElegantOTAClass::startUpdate(const String& modeArg, bool hasMode, String md5hash, bool hasHash,
                                 const String& combined, const String& filesystemHash) {
  _update_error_str = "";
  if (_reboot) {
    _update_error_str = "Device is restarting; wait before starting another update";
    return 409;
  }
  OTA_Mode mode = OTA_MODE_FIRMWARE;
  if (modeArg == "fs") {
    mode = OTA_MODE_FILESYSTEM;
  } else if (hasMode && modeArg != "fr" && modeArg != "firmware") {
    _update_error_str = "Invalid OTA mode";
    return 400;
  }
  _currentOtaMode = mode;
  this->logf("OTA Mode: %s", mode == OTA_MODE_FILESYSTEM ? "Filesystem" : "Firmware");

  if (hasHash && md5hash.length() != 32) {
    _update_error_str = "MD5 parameter invalid";
    return 400;
  }
  // Compatibility with the original UI's incorrect ArrayBuffer hash.
  if (md5hash.equalsIgnoreCase("441018525208457705bf09a8ee3c1093")) md5hash = "";

  #if defined(ESP32)
    if (combined != "" && combined != "firmware" && combined != "filesystem") {
      _update_error_str = "Invalid combined update step";
      return 400;
    }
    if ((combined == "firmware" && mode != OTA_MODE_FIRMWARE) ||
        (combined == "filesystem" && mode != OTA_MODE_FILESYSTEM)) {
      _update_error_str = "Combined update step does not match OTA mode";
      return 400;
    }
    if (combined == "firmware" && (md5hash.length() != 32 || filesystemHash.length() != 32)) {
      _update_error_str = "Both image checksums are required for a combined update";
      return 400;
    }
    if (mode == OTA_MODE_FILESYSTEM && _updater.hasPendingFirmware() &&
        !_pendingFilesystemHash.equalsIgnoreCase(md5hash)) {
      _update_error_str = "Filesystem does not match the pending firmware. Retry with the original filesystem or start Default again.";
      return 400;
    }
    if (combined == "filesystem" && !_updater.hasPendingFirmware()) {
      _update_error_str = "Pending firmware is unavailable. Start Default again.";
      return 409;
    }
    _combinedFirmwareUpload = combined == "firmware";
    _completeCombinedFilesystem = mode == OTA_MODE_FILESYSTEM && _updater.hasPendingFirmware();
    if (mode == OTA_MODE_FIRMWARE) {
      _updater.discardPendingFirmware();
      _pendingFilesystemHash = _combinedFirmwareUpload ? filesystemHash : "";
    }
  #else
    (void) filesystemHash;
    if (combined != "") {
      _update_error_str = "Combined updates are not supported on this device";
      return 400;
    }
  #endif

  #if DEBUGMODE >= 1
    Serial.setDebugOutput(true);
  #endif
  if (preUpdateCallback != NULL) preUpdateCallback();
  _uploadFinished = false;
  _uploadFailed = false;
  _endCallbackCalled = false;
  #if defined(ESP8266)
    uint32_t update_size = mode == OTA_MODE_FILESYSTEM ? ((size_t)FS_end - (size_t)FS_start) : ((ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000);
    if (mode == OTA_MODE_FILESYSTEM) close_all_fs();
    Update.runAsync(true);
    if (!Update.begin(update_size, mode == OTA_MODE_FILESYSTEM ? U_FS : U_FLASH)) {
      StreamString str;
      Update.printError(str);
      _update_error_str = str.c_str();
    } else if (md5hash.length()) {
      Update.setMD5(md5hash.c_str());
    }
  #elif defined(ESP32)
    bool started = mode == OTA_MODE_FILESYSTEM
      ? _updater.beginFilesystem(FsPartitionLabel, md5hash)
      : _updater.beginFirmware(md5hash);
    if (!started) _update_error_str = _updater.errorString();
  #endif
  if (this->hasUpdateError()) {
    this->logf("Failed to start update process: %s", _update_error_str.c_str());
    return 400;
  }
  return 200;
}

bool ElegantOTAClass::writeUpdate(uint8_t *data, size_t len, size_t total) {
  #if defined(ESP32)
    bool written = _updater.write(data, len);
    if (!written) _update_error_str = _updater.errorString();
  #else
    bool written = Update.write(data, len) == len;
  #endif
  if (!written) {
    _uploadFailed = true;
    if (_update_error_str.length() == 0) _update_error_str = "Failed to write update data";
    return false;
  }
  _current_progress_size += len;
  if (progressUpdateCallback != NULL) progressUpdateCallback(_current_progress_size, total);
  return true;
}

bool ElegantOTAClass::finishUpdate(const String& filename) {
  #if defined(ESP32)
    bool success = _updater.end(!_combinedFirmwareUpload);
    if (success && _completeCombinedFilesystem) {
      success = _updater.activatePendingFirmware();
      if (success) _pendingFilesystemHash = "";
    }
    if (!success) _update_error_str = _updater.errorString();
  #else
    bool success = Update.end(true);
    if (!success) {
      StreamString str;
      Update.printError(str);
      _update_error_str = str.c_str();
    }
  #endif
  if (postUpdateCallback != NULL) postUpdateCallback(success);
  _endCallbackCalled = true;
  if (!success) {
    _uploadFailed = true;
    this->logf("%s", _update_error_str.c_str());
    return false;
  }
  _uploadFinished = true;
  #if defined(ESP32)
    if (_updater.isFilesystemMode()) {
      this->logf("Filesystem update on partition '%s' finished, %u bytes written", FsPartitionLabel.c_str(), _updater.bytesWritten());
    }
  #endif
  this->logf("Update of %s complete", filename.c_str());
  if (_auto_reboot && !_combinedFirmwareUpload) {
    _reboot_request_millis = millis();
    _reboot = true;
  }
  return true;
}

bool ElegantOTAClass::uploadFailed() {
  bool failed = _uploadFailed || this->hasUpdateError() || !_uploadFinished;
  if (failed && _update_error_str.length() == 0) _update_error_str = "Upload was not completed";
  return failed;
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
    return this->_updater.hasError();
  #else
    return Update.hasError();
  #endif
}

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
  #if defined(ESP32)
    jsonRoot["combinedOTA"] = true;
  #else
    jsonRoot["combinedOTA"] = false;
  #endif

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
