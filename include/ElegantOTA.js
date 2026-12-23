/**
 * Lesbare (de-minifizierte) Version des <script type="module">-Blocks
 * aus include/ElegantOTA.html (Zeile 19 + 24).
 *
 * Der Original-Code ist ein Vite-Produktionsbuild und besteht aus 4 Teilen:
 *   1. Vite "modulepreload"-Polyfill
 *   2. Dark-Mode-Initialisierung und -Umschalter
 *   3. MD5-Bibliothek (npm-Pakete "crypt", "charenc", "is-buffer", "md5")
 *   4. Die eigentliche ElegantOTA-Upload-Logik
 */

/* =========================================================================
 * 1. Vite modulepreload-Polyfill
 *    (Standard-Code, den Vite in jeden Build einfügt. Er sorgt dafür, dass
 *    <link rel="modulepreload"> auch in Browsern ohne native Unterstützung
 *    funktioniert, indem die Module per fetch() vorgeladen werden.)
 * ========================================================================= */
(function polyfillModulePreload() {
  const relList = document.createElement("link").relList;
  if (relList && relList.supports && relList.supports("modulepreload")) {
    return; // Browser unterstützt modulepreload nativ -> nichts zu tun
  }

  // Bereits vorhandene preload-Links verarbeiten
  for (const link of document.querySelectorAll('link[rel="modulepreload"]')) {
    processPreload(link);
  }

  // Später dynamisch hinzugefügte preload-Links beobachten
  new MutationObserver((mutations) => {
    for (const mutation of mutations) {
      if (mutation.type !== "childList") continue;
      for (const node of mutation.addedNodes) {
        if (node.tagName === "LINK" && node.rel === "modulepreload") {
          processPreload(node);
        }
      }
    }
  }).observe(document, { childList: true, subtree: true });

  function getFetchOptions(link) {
    const options = {};
    if (link.integrity) options.integrity = link.integrity;
    if (link.referrerPolicy) options.referrerPolicy = link.referrerPolicy;
    if (link.crossOrigin === "use-credentials") {
      options.credentials = "include";
    } else if (link.crossOrigin === "anonymous") {
      options.credentials = "omit";
    } else {
      options.credentials = "same-origin";
    }
    return options;
  }

  function processPreload(link) {
    if (link.ep) return; // "ep" = already processed
    link.ep = true;
    fetch(link.href, getFetchOptions(link));
  }
})();

/* =========================================================================
 * 2. Dark Mode
 * ========================================================================= */

// Initialzustand: gespeicherte Einstellung oder System-Präferenz
if (
  localStorage.theme === "dark" ||
  (!("theme" in localStorage) &&
    window.matchMedia("(prefers-color-scheme: dark)").matches)
) {
  document.documentElement.classList.add("dark");
  document.getElementById("darkModeCheckbox").checked = true;
} else {
  document.documentElement.classList.remove("dark");
  document.getElementById("darkModeCheckbox").checked = false;
}

// Umschalter
document
  .getElementById("darkModeCheckbox")
  .addEventListener("click", function () {
    if (document.getElementById("darkModeCheckbox").checked) {
      document.documentElement.classList.add("dark");
      localStorage.theme = "dark";
    } else {
      document.documentElement.classList.remove("dark");
      localStorage.theme = "light";
    }
  });

/* =========================================================================
 * 3. MD5-Bibliothek
 *    Gebündelte Versionen der npm-Pakete "crypt", "charenc", "is-buffer"
 *    und "md5" (alle MIT/BSD-lizenziert). Wird benutzt, um vor dem Upload
 *    die MD5-Prüfsumme der Firmware-Datei zu berechnen.
 * ========================================================================= */

/* ---- npm-Paket "crypt": Hilfsfunktionen für Bit-/Byte-Operationen ---- */
const crypt = (function () {
  const base64map =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

  return {
    // Bits nach links rotieren
    rotl: function (n, b) {
      return (n << b) | (n >>> (32 - b));
    },

    // Bits nach rechts rotieren
    rotr: function (n, b) {
      return (n << (32 - b)) | (n >>> b);
    },

    // Byte-Reihenfolge (Endianness) eines Wortes oder Wort-Arrays drehen
    endian: function (n) {
      if (n.constructor == Number) {
        return (
          (crypt.rotl(n, 8) & 0x00ff00ff) | (crypt.rotl(n, 24) & 0xff00ff00)
        );
      }
      for (let i = 0; i < n.length; i++) {
        n[i] = crypt.endian(n[i]);
      }
      return n;
    },

    // n zufällige Bytes erzeugen
    randomBytes: function (n) {
      const bytes = [];
      for (; n > 0; n--) {
        bytes.push(Math.floor(Math.random() * 256));
      }
      return bytes;
    },

    // Byte-Array -> Array aus 32-Bit-Wörtern (big-endian)
    bytesToWords: function (bytes) {
      const words = [];
      for (let i = 0, b = 0; i < bytes.length; i++, b += 8) {
        words[b >>> 5] |= bytes[i] << (24 - (b % 32));
      }
      return words;
    },

    // Array aus 32-Bit-Wörtern -> Byte-Array
    wordsToBytes: function (words) {
      const bytes = [];
      for (let b = 0; b < words.length * 32; b += 8) {
        bytes.push((words[b >>> 5] >>> (24 - (b % 32))) & 0xff);
      }
      return bytes;
    },

    // Byte-Array -> Hex-String
    bytesToHex: function (bytes) {
      const hex = [];
      for (let i = 0; i < bytes.length; i++) {
        hex.push((bytes[i] >>> 4).toString(16));
        hex.push((bytes[i] & 0xf).toString(16));
      }
      return hex.join("");
    },

    // Hex-String -> Byte-Array
    hexToBytes: function (hex) {
      const bytes = [];
      for (let c = 0; c < hex.length; c += 2) {
        bytes.push(parseInt(hex.substr(c, 2), 16));
      }
      return bytes;
    },

    // Byte-Array -> Base64-String
    bytesToBase64: function (bytes) {
      const base64 = [];
      for (let i = 0; i < bytes.length; i += 3) {
        const triplet = (bytes[i] << 16) | (bytes[i + 1] << 8) | bytes[i + 2];
        for (let j = 0; j < 4; j++) {
          if (i * 8 + j * 6 <= bytes.length * 8) {
            base64.push(base64map.charAt((triplet >>> (6 * (3 - j))) & 0x3f));
          } else {
            base64.push("=");
          }
        }
      }
      return base64.join("");
    },

    // Base64-String -> Byte-Array
    base64ToBytes: function (base64) {
      base64 = base64.replace(/[^A-Z0-9+\/]/gi, "");
      const bytes = [];
      for (let i = 0, imod4 = 0; i < base64.length; imod4 = ++i % 4) {
        if (imod4 === 0) continue;
        bytes.push(
          ((base64map.indexOf(base64.charAt(i - 1)) &
            (Math.pow(2, -2 * imod4 + 8) - 1)) <<
            (imod4 * 2)) |
            (base64map.indexOf(base64.charAt(i)) >>> (6 - imod4 * 2))
        );
      }
      return bytes;
    },
  };
})();

/* ---- npm-Paket "charenc": String <-> Byte-Array Konvertierung ---- */
const charenc = {
  utf8: {
    stringToBytes: function (str) {
      return charenc.bin.stringToBytes(unescape(encodeURIComponent(str)));
    },
    bytesToString: function (bytes) {
      return decodeURIComponent(escape(charenc.bin.bytesToString(bytes)));
    },
  },
  bin: {
    stringToBytes: function (str) {
      const bytes = [];
      for (let i = 0; i < str.length; i++) {
        bytes.push(str.charCodeAt(i) & 0xff);
      }
      return bytes;
    },
    bytesToString: function (bytes) {
      const chars = [];
      for (let i = 0; i < bytes.length; i++) {
        chars.push(String.fromCharCode(bytes[i]));
      }
      return chars.join("");
    },
  },
};

/* ---- npm-Paket "is-buffer" (Feross Aboukhadijeh, MIT) ---- */
function isBuffer(obj) {
  return obj != null && (isRealBuffer(obj) || isSlowBuffer(obj) || !!obj._isBuffer);
}

function isRealBuffer(obj) {
  return (
    !!obj.constructor &&
    typeof obj.constructor.isBuffer === "function" &&
    obj.constructor.isBuffer(obj)
  );
}

function isSlowBuffer(obj) {
  return (
    typeof obj.readFloatLE === "function" &&
    typeof obj.slice === "function" &&
    isRealBuffer(obj.slice(0, 0))
  );
}

/* ---- npm-Paket "md5": der eigentliche MD5-Algorithmus (RFC 1321) ---- */
const md5 = (function () {
  const digest = function (message, options) {
    // Eingabe in ein Byte-Array konvertieren
    if (message.constructor == String) {
      if (options && options.encoding === "binary") {
        message = charenc.bin.stringToBytes(message);
      } else {
        message = charenc.utf8.stringToBytes(message);
      }
    } else if (isBuffer(message)) {
      message = Array.prototype.slice.call(message, 0);
    } else if (
      !Array.isArray(message) &&
      message.constructor !== Uint8Array
    ) {
      message = message.toString();
    }

    let m = crypt.bytesToWords(message);
    const l = message.length * 8;

    // MD5-Initialwerte (A, B, C, D)
    let a = 1732584193; // 0x67452301
    let b = -271733879; // 0xefcdab89
    let c = -1732584194; // 0x98badcfe
    let d = 271733878; // 0x10325476

    // Endianness anpassen
    for (let i = 0; i < m.length; i++) {
      m[i] =
        (((m[i] << 8) | (m[i] >>> 24)) & 0x00ff00ff) |
        (((m[i] << 24) | (m[i] >>> 8)) & 0xff00ff00);
    }

    // Padding anfügen
    m[l >>> 5] |= 0x80 << l % 32;
    m[(((l + 64) >>> 9) << 4) + 14] = l;

    const FF = digest._ff;
    const GG = digest._gg;
    const HH = digest._hh;
    const II = digest._ii;

    // Verarbeitung in 512-Bit-Blöcken (16 Wörter)
    for (let i = 0; i < m.length; i += 16) {
      const aa = a;
      const bb = b;
      const cc = c;
      const dd = d;

      // Runde 1
      a = FF(a, b, c, d, m[i + 0], 7, -680876936);
      d = FF(d, a, b, c, m[i + 1], 12, -389564586);
      c = FF(c, d, a, b, m[i + 2], 17, 606105819);
      b = FF(b, c, d, a, m[i + 3], 22, -1044525330);
      a = FF(a, b, c, d, m[i + 4], 7, -176418897);
      d = FF(d, a, b, c, m[i + 5], 12, 1200080426);
      c = FF(c, d, a, b, m[i + 6], 17, -1473231341);
      b = FF(b, c, d, a, m[i + 7], 22, -45705983);
      a = FF(a, b, c, d, m[i + 8], 7, 1770035416);
      d = FF(d, a, b, c, m[i + 9], 12, -1958414417);
      c = FF(c, d, a, b, m[i + 10], 17, -42063);
      b = FF(b, c, d, a, m[i + 11], 22, -1990404162);
      a = FF(a, b, c, d, m[i + 12], 7, 1804603682);
      d = FF(d, a, b, c, m[i + 13], 12, -40341101);
      c = FF(c, d, a, b, m[i + 14], 17, -1502002290);
      b = FF(b, c, d, a, m[i + 15], 22, 1236535329);

      // Runde 2
      a = GG(a, b, c, d, m[i + 1], 5, -165796510);
      d = GG(d, a, b, c, m[i + 6], 9, -1069501632);
      c = GG(c, d, a, b, m[i + 11], 14, 643717713);
      b = GG(b, c, d, a, m[i + 0], 20, -373897302);
      a = GG(a, b, c, d, m[i + 5], 5, -701558691);
      d = GG(d, a, b, c, m[i + 10], 9, 38016083);
      c = GG(c, d, a, b, m[i + 15], 14, -660478335);
      b = GG(b, c, d, a, m[i + 4], 20, -405537848);
      a = GG(a, b, c, d, m[i + 9], 5, 568446438);
      d = GG(d, a, b, c, m[i + 14], 9, -1019803690);
      c = GG(c, d, a, b, m[i + 3], 14, -187363961);
      b = GG(b, c, d, a, m[i + 8], 20, 1163531501);
      a = GG(a, b, c, d, m[i + 13], 5, -1444681467);
      d = GG(d, a, b, c, m[i + 2], 9, -51403784);
      c = GG(c, d, a, b, m[i + 7], 14, 1735328473);
      b = GG(b, c, d, a, m[i + 12], 20, -1926607734);

      // Runde 3
      a = HH(a, b, c, d, m[i + 5], 4, -378558);
      d = HH(d, a, b, c, m[i + 8], 11, -2022574463);
      c = HH(c, d, a, b, m[i + 11], 16, 1839030562);
      b = HH(b, c, d, a, m[i + 14], 23, -35309556);
      a = HH(a, b, c, d, m[i + 1], 4, -1530992060);
      d = HH(d, a, b, c, m[i + 4], 11, 1272893353);
      c = HH(c, d, a, b, m[i + 7], 16, -155497632);
      b = HH(b, c, d, a, m[i + 10], 23, -1094730640);
      a = HH(a, b, c, d, m[i + 13], 4, 681279174);
      d = HH(d, a, b, c, m[i + 0], 11, -358537222);
      c = HH(c, d, a, b, m[i + 3], 16, -722521979);
      b = HH(b, c, d, a, m[i + 6], 23, 76029189);
      a = HH(a, b, c, d, m[i + 9], 4, -640364487);
      d = HH(d, a, b, c, m[i + 12], 11, -421815835);
      c = HH(c, d, a, b, m[i + 15], 16, 530742520);
      b = HH(b, c, d, a, m[i + 2], 23, -995338651);

      // Runde 4
      a = II(a, b, c, d, m[i + 0], 6, -198630844);
      d = II(d, a, b, c, m[i + 7], 10, 1126891415);
      c = II(c, d, a, b, m[i + 14], 15, -1416354905);
      b = II(b, c, d, a, m[i + 5], 21, -57434055);
      a = II(a, b, c, d, m[i + 12], 6, 1700485571);
      d = II(d, a, b, c, m[i + 3], 10, -1894986606);
      c = II(c, d, a, b, m[i + 10], 15, -1051523);
      b = II(b, c, d, a, m[i + 1], 21, -2054922799);
      a = II(a, b, c, d, m[i + 8], 6, 1873313359);
      d = II(d, a, b, c, m[i + 15], 10, -30611744);
      c = II(c, d, a, b, m[i + 6], 15, -1560198380);
      b = II(b, c, d, a, m[i + 13], 21, 1309151649);
      a = II(a, b, c, d, m[i + 4], 6, -145523070);
      d = II(d, a, b, c, m[i + 11], 10, -1120210379);
      c = II(c, d, a, b, m[i + 2], 15, 718787259);
      b = II(b, c, d, a, m[i + 9], 21, -343485551);

      a = (a + aa) >>> 0;
      b = (b + bb) >>> 0;
      c = (c + cc) >>> 0;
      d = (d + dd) >>> 0;
    }

    return crypt.endian([a, b, c, d]);
  };

  // Die vier MD5-Hilfsfunktionen
  digest._ff = function (a, b, c, d, x, s, t) {
    const n = a + ((b & c) | (~b & d)) + (x >>> 0) + t;
    return ((n << s) | (n >>> (32 - s))) + b;
  };
  digest._gg = function (a, b, c, d, x, s, t) {
    const n = a + ((b & d) | (c & ~d)) + (x >>> 0) + t;
    return ((n << s) | (n >>> (32 - s))) + b;
  };
  digest._hh = function (a, b, c, d, x, s, t) {
    const n = a + (b ^ c ^ d) + (x >>> 0) + t;
    return ((n << s) | (n >>> (32 - s))) + b;
  };
  digest._ii = function (a, b, c, d, x, s, t) {
    const n = a + (c ^ (b | ~d)) + (x >>> 0) + t;
    return ((n << s) | (n >>> (32 - s))) + b;
  };

  digest._blocksize = 16;
  digest._digestsize = 16;

  // Öffentliche API: md5(message, options)
  return function (message, options) {
    if (message == null) {
      throw new Error("Illegal argument " + message);
    }
    const digestBytes = crypt.wordsToBytes(digest(message, options));
    if (options && options.asBytes) return digestBytes;
    if (options && options.asString) {
      return charenc.bin.bytesToString(digestBytes);
    }
    return crypt.bytesToHex(digestBytes);
  };
})();

/* =========================================================================
 * 4. ElegantOTA Upload-Logik
 * ========================================================================= */

/** Element per ID einblenden (Tailwind-Klasse "hidden" entfernen) */
const show = (id) => {
  document.getElementById(id).classList.remove("hidden");
};

/** Element per ID ausblenden (Tailwind-Klasse "hidden" hinzufügen) */
const hide = (id) => {
  document.getElementById(id).classList.add("hidden");
};

let alertTimeout;
const clearAlert = () => {
  clearTimeout(alertTimeout);
  const hint = document.getElementById("hintMultipleModes");
  hint.style.display = "none";
  hint.textContent = "";
};

const showAlert = (message, isError = false) => {
  clearTimeout(alertTimeout);
  const hint = document.getElementById("hintMultipleModes");
  hint.classList.toggle("ota-alert-error", isError);
  hint.setAttribute("aria-live", isError ? "assertive" : "polite");
  hint.textContent = message;
  hint.style.display = "flex";
  alertTimeout = setTimeout(clearAlert, 5000);
};

const setProgressTitle = (text) => {
  document.getElementById("progressTitle").textContent = text;
};

const setErrorTitle = (text) => {
  document.getElementById("errorTitle").textContent = text;
};

const setErrorReason = (text) => {
  document.getElementById("errorReason").textContent = text;
};

/** MD5-Prüfsumme einer Datei berechnen (als Hex-String) */
const getFileMD5 = async (file) =>
  new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = function (event) {
      resolve(md5(new Uint8Array(event.target.result)));
    };
    reader.onerror = () => reject(new Error("Could not read the file"));
    reader.onabort = () => reject(new Error("File reading was interrupted"));
    reader.readAsArrayBuffer(file);
  });

const showProgress = () => {
  hide("uploadColumn");
  hide("settingsColumn");
  show("progressColumn");
};

const showError = (title, reason) => {
  hide("progressColumn");
  show("errorColumn");
  setErrorTitle(title);
  setErrorReason(reason);
};

const uploadFile = async (file, mode, hash, extra = {}) => {
  setProgressTitle("Starting " + (mode === "fr" ? "firmware" : "filesystem") + " update");
  const params = new URLSearchParams({ mode, hash, ...extra });
  const response = await fetch(`/ota/start?${params}`);
  if (!response.ok) {
    throw new Error((await response.text()) || `Start failed (${response.status})`);
  }

  await new Promise((resolve, reject) => {
    const formData = new FormData();
    const xhr = new XMLHttpRequest();
    xhr.open("POST", "/ota/upload");
    document.getElementById("progressBar").style.width = "0%";
    document.getElementById("progressValue").textContent = "0%";
    xhr.upload.onprogress = function (event) {
      if (event.lengthComputable) {
        const percent = Math.round((event.loaded / event.total) * 100);
        document.getElementById("progressBar").style.width = percent + "%";
        document.getElementById("progressValue").textContent = percent + "%";
      }
    };
    xhr.onload = function () {
      if (xhr.status === 200) resolve();
      else reject(new Error(xhr.responseText || `Upload failed (${xhr.status})`));
    };
    xhr.onerror = () => reject(new Error("Connection lost during upload"));
    xhr.onabort = () => reject(new Error("Upload was interrupted"));
    formData.append("file", file, file.name);
    xhr.send(formData);
    setProgressTitle("Uploading " + file.name);
  });
};

const startOTA = async (file, mode) => {
  showProgress();
  try {
    await uploadFile(file, mode, await getFileMD5(file));
    hide("progressColumn");
    show("successColumn");
  } catch (error) {
    const type = mode === "fr" ? "Firmware" : "Filesystem";
    showError(type + " update failed", error.message + ". Select " + type +
      " and retry with the correct image. If a combined update was interrupted by a device restart, run Default again.");
  }
};

const startCombinedOTA = async (firmware, filesystem) => {
  showProgress();
  let step = "Preparing";
  try {
    setProgressTitle("Checking images");
    const firmwareHash = await getFileMD5(firmware);
    const filesystemHash = await getFileMD5(filesystem);
    step = "Firmware";
    await uploadFile(firmware, "fr", firmwareHash, {
      combined: "firmware",
      filesystemHash,
    });
    step = "Filesystem";
    await uploadFile(filesystem, "fs", filesystemHash, { combined: "filesystem" });
    hide("progressColumn");
    show("successColumn");
  } catch (error) {
    const advice = step === "Filesystem"
      ? "The filesystem may be incomplete and cannot be rolled back. Select Filesystem and retry the same image. If the device restarted or the pending firmware is unavailable, run Default again."
      : step === "Firmware"
        ? "Select Firmware to retry the firmware image, or run Default again to update both images."
        : "Check both images and run Default again.";
    showError(step + " update failed", error.message + ". " + advice);
  }
};

const validateFiles = (files) => {
  if (files.length !== 1) {
    showAlert("You can only upload one (.bin) file at a time.", true);
    return false;
  }
  if (files[0].name.split(".").pop() != "bin") {
    showAlert("You can only upload (.bin) files.", true);
    return false;
  }
  return true;
};

const validateOtaMode = (mode) => {
  if (mode === "default") {
    showAlert("Default OTA-Mode cannot be used with a local file. Select Firmware or Filesystem first.", true);
    return false;
  }
  if (mode !== "fr" && mode !== "fs") {
    showAlert("Select OTA-Mode first", true);
    return false;
  }
  return true;
};

// Klick auf den Upload-Button öffnet den (versteckten) Datei-Dialog
const uploadButton = document.getElementById("uploadButton");
const fileInput = document.getElementById("fileInput");

uploadButton.addEventListener("click", function (event) {
  event.preventDefault();
  const version = document.getElementById("versions");
  const modeSelect = document.getElementById("otaMode");
  const mode = modeSelect.value;
  if (version.value) {
    version.value = "";
    version.dispatchEvent(new Event("change"));
    if (mode === "fr" || mode === "fs") modeSelect.value = mode;
  }
  updateMultipleModesHint();
  if (!validateOtaMode(modeSelect.value)) return;
  fileInput.click();
});

/** Callback des Datei-Inputs (im HTML als onFileInput referenziert) */
function onFileInput(files, mode = document.getElementById("otaMode").value) {
  if (!validateOtaMode(mode)) return false;
  if (!validateFiles(files)) return false;
  startOTA(files[0], mode);
}

/** Seite neu laden, um die Ansicht zurückzusetzen */
function resetView() {
  window.location.reload();
}

// Globale Exporte für die Verwendung in HTML-Attributen
window.onFileInput = onFileInput;
window.startCombinedOTA = startCombinedOTA;
window.resetView = resetView;
window.showAlert = showAlert;
window.clearAlert = clearAlert;
