/**
 * @name ElegantOTA Updater
 * @brief Self-contained OTA updater for ESP32, independent of the Arduino Update class.
 *
 * Firmware updates are performed through the official IDF OTA API
 * (esp_ota_begin/write/end + esp_ota_set_boot_partition), filesystem
 * updates directly through the esp_partition API.
 *
 * Needed because newer arduino-esp32 cores ignore the partition label
 * passed to Update.begin() and would always flash the first SPIFFS
 * partition instead of the requested one.
 */

#ifndef ELEGANTOTA_UPDATER_H
#define ELEGANTOTA_UPDATER_H

#if defined(ESP32)

#include <Arduino.h>
#include "MD5Builder.h"
#include "esp_partition.h"
#include "esp_ota_ops.h"

#ifndef SPI_FLASH_SEC_SIZE
  #define SPI_FLASH_SEC_SIZE 4096
#endif

class Updater {
  public:
    enum Mode { MODE_NONE, MODE_FIRMWARE, MODE_FILESYSTEM };

    ~Updater();

    /**
     * @brief Start a firmware update on the next OTA app partition
     * @param md5hash expected MD5 hash of the uploaded image ("" to skip verification)
     * @return true on success
     */
    bool beginFirmware(const String& md5hash = "");

    /**
     * @brief Start a filesystem update
     * @param partitionLabel label of the target partition (must match partitions.csv);
     *                       "" selects the first SPIFFS/LittleFS/FAT data partition
     * @param md5hash expected MD5 hash of the uploaded image ("" to skip verification)
     * @return true on success
     */
    bool beginFilesystem(const String& partitionLabel, const String& md5hash = "");

    /**
     * @brief Write a chunk of uploaded data to the target partition
     * @return true on success
     */
    bool write(uint8_t* data, size_t len);

    /**
     * @brief Finalize the update: verify the MD5 hash and, for firmware
     *        updates, validate the image and optionally switch the boot partition
     * @param activateFirmware false keeps a validated image pending
     * @return true on success
     */
    bool end(bool activateFirmware = true);

    bool hasPendingFirmware() const { return _pending_partition != nullptr; }
    bool activatePendingFirmware();
    void discardPendingFirmware() { _pending_partition = nullptr; }

    /**
     * @brief Get the current update mode
     */
    Mode mode() const { return _mode; }

    /**
     * @brief Check whether a filesystem update is running
     */
    bool isFilesystemMode() const { return _mode == MODE_FILESYSTEM; }

    /**
     * @brief Check whether the update has failed
     */
    bool hasError() const { return _error; }

    /**
     * @brief Get the error message of the last failure
     */
    const String& errorString() const { return _error_str; }

    /**
     * @brief Get the number of payload bytes written to the partition
     */
    size_t bytesWritten() const { return _written; }

  private:
    /**
     * @brief Reset the internal state for a new update, aborting a stale one
     */
    void reset();

    /**
     * @brief Erase and write the currently buffered sector to flash (filesystem mode)
     */
    bool flushBuffer();

    /**
     * @brief Set the error state and message
     * @return always false, for convenient 'return fail(...)' usage
     */
    bool fail(const String& message);

    const esp_partition_t* _partition = nullptr;
    const esp_partition_t* _pending_partition = nullptr;
    esp_ota_handle_t _ota_handle = 0;
    bool        _ota_handle_valid = false;
    uint8_t*    _buffer = nullptr;
    size_t      _buffer_len = 0;
    size_t      _written = 0;
    Mode        _mode = MODE_NONE;
    bool        _error = false;
    String      _error_str = "";
    String      _target_md5 = "";
    MD5Builder  _md5;
};

#endif  // ESP32

#endif  // ELEGANTOTA_UPDATER_H
