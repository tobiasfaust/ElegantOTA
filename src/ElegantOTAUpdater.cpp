#include "ElegantOTAUpdater.h"
#if defined(ESP32)

Updater::~Updater() {
  if (_buffer) {
    free(_buffer);
    _buffer = nullptr;
  }
}

bool Updater::fail(const String& message) {
  if (_ota_handle_valid) {
    esp_ota_abort(_ota_handle);
    _ota_handle_valid = false;
  }
  _error_str = message + "\n";
  _error = true;
  return false;
}

void Updater::reset() {
  // abort a stale firmware update, e.g. when a previous upload was interrupted
  if (_ota_handle_valid) {
    esp_ota_abort(_ota_handle);
    _ota_handle_valid = false;
  }
  _partition = nullptr;
  _buffer_len = 0;
  _written = 0;
  _error = false;
  _error_str = "";
  _md5 = MD5Builder();
  _md5.begin();
}

bool Updater::beginFirmware(const String& md5hash) {
  reset();
  _mode = MODE_FIRMWARE;
  _target_md5 = md5hash;

  _partition = esp_ota_get_next_update_partition(NULL);
  if (!_partition || _partition == esp_ota_get_running_partition()) {
    return fail("No OTA app partition available");
  }

  // OTA_WITH_SEQUENTIAL_WRITES erases the partition incrementally while
  // writing, instead of blocking for a full-partition erase up front
  esp_err_t err = esp_ota_begin(_partition, OTA_WITH_SEQUENTIAL_WRITES, &_ota_handle);
  if (err != ESP_OK) {
    return fail("esp_ota_begin failed: " + String(esp_err_to_name(err)));
  }
  _ota_handle_valid = true;
  return true;
}

bool Updater::beginFilesystem(const String& partitionLabel, const String& md5hash) {
  reset();
  _mode = MODE_FILESYSTEM;
  _target_md5 = md5hash;

  if (partitionLabel != "") {
    _partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, partitionLabel.c_str());
    if (!_partition) {
      return fail("Partition '" + partitionLabel + "' not found");
    }
  } else {
    // no label given: fall back to the first filesystem data partition
    _partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, NULL);
    if (!_partition) {
      _partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_LITTLEFS, NULL);
    }
    if (!_partition) {
      _partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, NULL);
    }
    if (!_partition) {
      return fail("No filesystem partition found");
    }
  }

  if (!_buffer) {
    _buffer = (uint8_t*) malloc(SPI_FLASH_SEC_SIZE);
  }
  if (!_buffer) {
    return fail("Could not allocate sector buffer");
  }
  return true;
}

bool Updater::write(uint8_t* data, size_t len) {
  if (_error || _mode == MODE_NONE || !_partition) return false;

  if (_mode == MODE_FIRMWARE) {
    _md5.add(data, len);
    esp_err_t err = esp_ota_write(_ota_handle, data, len);
    if (err != ESP_OK) {
      return fail("esp_ota_write failed: " + String(esp_err_to_name(err)));
    }
    _written += len;
    return true;
  }

  // filesystem mode: buffer sector-wise and erase/write directly
  while (len) {
    size_t space = SPI_FLASH_SEC_SIZE - _buffer_len;
    size_t toCopy = (len < space) ? len : space;
    memcpy(_buffer + _buffer_len, data, toCopy);
    _buffer_len += toCopy;
    data += toCopy;
    len -= toCopy;

    if (_buffer_len == SPI_FLASH_SEC_SIZE) {
      if (!flushBuffer()) return false;
    }
  }
  return true;
}

bool Updater::flushBuffer() {
  if (_buffer_len == 0) return true;

  if (_written + _buffer_len > _partition->size) {
    return fail("Image too large for partition '" + String(_partition->label) + "'");
  }

  _md5.add(_buffer, _buffer_len);

  // pad a partial (final) sector with 0xFF, matching the erased flash state
  if (_buffer_len < SPI_FLASH_SEC_SIZE) {
    memset(_buffer + _buffer_len, 0xFF, SPI_FLASH_SEC_SIZE - _buffer_len);
  }

  if (esp_partition_erase_range(_partition, _written, SPI_FLASH_SEC_SIZE) != ESP_OK) {
    return fail("Flash erase failed");
  }
  if (esp_partition_write(_partition, _written, _buffer, SPI_FLASH_SEC_SIZE) != ESP_OK) {
    return fail("Flash write failed");
  }

  _written += _buffer_len;
  _buffer_len = 0;
  return true;
}

bool Updater::end(bool activateFirmware) {
  if (_error || _mode == MODE_NONE) return false;

  if (_mode == MODE_FILESYSTEM && !flushBuffer()) return false;

  _md5.calculate();
  if (_target_md5.length() == 32 && !_target_md5.equalsIgnoreCase(_md5.toString())) {
    return fail("MD5 mismatch: expected " + _target_md5 + ", got " + _md5.toString());
  }

  if (_mode == MODE_FIRMWARE) {
    // validates the written app image (magic byte, checksum, secure boot)
    esp_err_t err = esp_ota_end(_ota_handle);
    _ota_handle_valid = false;
    if (err != ESP_OK) {
      return fail("Image validation failed: " + String(esp_err_to_name(err)));
    }
    _pending_partition = _partition;
    if (activateFirmware && !activatePendingFirmware()) return false;
  }

  return true;
}

bool Updater::activatePendingFirmware() {
  if (!_pending_partition) return fail("No pending firmware update");
  esp_err_t err = esp_ota_set_boot_partition(_pending_partition);
  if (err != ESP_OK) {
    return fail("Setting boot partition failed: " + String(esp_err_to_name(err)));
  }
  _pending_partition = nullptr;
  return true;
}

#endif  // ESP32
