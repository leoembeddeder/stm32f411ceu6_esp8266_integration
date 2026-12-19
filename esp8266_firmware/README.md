# ESP8266 Firmware for STM32 Communication

This Arduino sketch runs on the ESP8266 and provides UTC time and weather forecasts to your STM32 via UART.

## Quick Start

### 1. Install Arduino IDE

Download from: https://www.arduino.cc/en/software

### 2. Install ESP8266 Board Support

1. Open Arduino IDE
2. Go to **File → Preferences**
3. In "Additional Board Manager URLs", add:
   ```
   http://arduino.esp8266.com/stable/package_esp8266com_index.json
   ```
4. Go to **Tools → Board → Boards Manager**
5. Search for "esp8266"
6. Install "**esp8266 by ESP8266 Community**"

### 3. Install Required Libraries

Go to **Tools → Manage Libraries** and install:

- **NTPClient** by Fabrice Weinberg
- **ArduinoJson** by Benoit Blanchon (version 6.x)

*(ESP8266WiFi, ESP8266HTTPClient are already included with ESP8266 board support)*

### 4. Configure the Sketch

The STM32 sends WiFi credentials, the OpenWeatherMap API key, city and country over UART during setup. Configure these values on the STM32.

### 5. Upload to ESP8266

1. Connect ESP8266 via USB
2. In Arduino IDE:
   - **Tools → Board** → Select your board (e.g., "NodeMCU 1.0" or "LOLIN(WEMOS) D1 R2 & mini")
   - **Tools → Port** → Select the correct COM port
   - **Tools → Upload Speed** → 115200
3. Click **Upload** (→ button)

### 6. Test with Serial Monitor

1. Open **Tools → Serial Monitor**
2. Set baud rate to **115200**
3. Type commands:
   - `TIME` → Should return: `TIME:2026-01-08T12:34:56Z`
   - `WEATHER` → Should return: `WEATHER:71,22,Clear,45,10`

### 7. Connect to STM32

**Wiring:**
```
ESP8266         STM32F411CE
-------         -----------
TX (GPIO1)  --> PA3 (USART2_RX)
RX (GPIO3)  <-- PA2 (USART2_TX)
GND         --- GND
3.3V        --- External regulator (see below)
```

**Power:**
- **⚠️ Important:** ESP8266 needs 300-400mA during WiFi transmission
- STM32's 3.3V pin provides only ~50mA
- **Use external regulator** (AMS1117-3.3V) or power ESP via USB

## Protocol Reference

### Commands (STM32 → ESP8266)
```
TIME\n          - Request current time from NTP
WEATHER\n       - Request weather data
```

### Responses (ESP8266 → STM32)
```
TIME:2026-01-08T12:34:56Z\n
WEATHER:71,22,Clear,45,10\n         (temp_f, temp_c, condition, humidity, precip_chance)
ERROR:message\n
```

## Customization

### Change Update Intervals

```cpp
// In the sketch:
const unsigned long WEATHER_CACHE_TIME = 900000;  // 15 minutes (in ms)
```

### Add More Cities

Modify the `WEATHER_CITY` and `WEATHER_COUNTRY_CODE`:
```cpp
const char* WEATHER_CITY = "London";
const char* WEATHER_COUNTRY_CODE = "GB";
```

### Support Multiple Commands

You can extend `processCommand()` to handle more requests:

```cpp
void processCommand(String cmd) {
  cmd.trim();

  if (cmd == "TIME") {
    handleTimeRequest();
  }
  else if (cmd == "WEATHER") {
    handleWeatherRequest();
  }
  else if (cmd.startsWith("WEATHER:")) {
    String city = cmd.substring(8);
    handleWeatherRequest(city);  // Custom city
  }
  // Add more commands here...
}
```

## Troubleshooting

### ESP8266 Won't Connect to WiFi
- Check SSID and password are correct
- Make sure WiFi is 2.4GHz (ESP8266 doesn't support 5GHz)
- Check signal strength (move closer to router)

### "ERROR:HTTP_401" (Unauthorized)
- Check API keys are correct
- Make sure API key is activated (can take a few minutes)

### "ERROR:HTTP_429" (Too Many Requests)
- You've exceeded free tier limits
- Wait or upgrade to paid plan

### No Response from ESP8266
- Check wiring (TX→RX, RX→TX, not TX→TX)
- Check baud rate matches (115200)
- Use Serial Monitor to test ESP independently

### Weather Data Incorrect
- Check timezone offset: `UTC_OFFSET_SEC`
- OpenWeatherMap uses UTC by default

## Alternative APIs

### Weather Alternatives:
- **WeatherAPI.com** - 1M calls/month free
- **OpenMeteo** - Free, no API key needed
- **WeatherStack** - 1000 calls/month free

## Performance

- **Boot time:** ~2-3 seconds
- **NTP update:** ~200ms
- **Weather API:** ~500-1000ms
- **Idle power:** ~70mA
- **Active WiFi:** ~150-300mA peak

## Board Compatibility

Tested on:
- ✅ NodeMCU v1.0
- ✅ Wemos D1 Mini
- ✅ ESP-01 (needs USB adapter for programming)
- ✅ ESP-12F

Should work on any ESP8266 module with UART0 (GPIO1/GPIO3).

## License

Free to use and modify for your projects.

## Support

For ESP8266-specific issues, check:
- ESP8266 Arduino Core: https://github.com/esp8266/Arduino
- Community Forum: https://www.esp8266.com/
