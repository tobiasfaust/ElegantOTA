das elop.cpp bauen
<pre>
python .\scripts\generate_hex.py
</pre>

GitHub Actions compiles the synchronous and asynchronous examples for both
ESP32 and ESP8266 on every push and pull request. To run a build locally:
<pre>
$env:PLATFORMIO_SRC_DIR = "examples\Demo"
pio run -e esp32-sync
</pre>
For async builds, select `examples\AsyncDemo` instead:
<pre>
$env:PLATFORMIO_SRC_DIR = "examples\AsyncDemo"
pio run -e esp8266-async
</pre>