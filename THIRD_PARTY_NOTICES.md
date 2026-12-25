# Third-party notices

The firmware images built from this repo, and written by the web flasher at
[cardputer.philmill.dev](https://cardputer.philmill.dev), contain software by others. This
lists it with its licence. The code in this repo itself is under the [MIT License](LICENSE).

## In the firmware images

| Software | Version | Licence | Copyright |
|---|---|---|---|
| [ESP-IDF](https://github.com/espressif/esp-idf) | 5.4.1 | Apache-2.0 | Espressif Systems (Shanghai) Co., Ltd. |
| [esp_tinyusb](https://components.espressif.com/components/espressif/esp_tinyusb) | 1.7.6 | Apache-2.0 | Espressif Systems (Shanghai) Co., Ltd. |
| [TinyUSB](https://github.com/hathach/tinyusb) | 0.21.0 | MIT | Copyright (c) 2012-2026, Ha Thach (tinyusb.org) |
| [M5GFX](https://github.com/m5stack/M5GFX) | 0.2.15 | MIT | Copyright (c) 2021 M5Stack |
| [esp_littlefs](https://github.com/joltwallet/esp_littlefs) | 1.23.1 | MIT | Copyright 2020 Brian Pugh |
| [littlefs](https://github.com/littlefs-project/littlefs) | bundled with esp_littlefs | BSD-3-Clause | Copyright (c) 2022, The littlefs authors. Copyright (c) 2017, Arm Limited. All rights reserved. |
| [BMI270 Sensor API](https://github.com/boschsensortec/BMI270_SensorAPI) config file | 2.86.1 | BSD-3-Clause | Copyright (c) 2023 Bosch Sensortec GmbH. All rights reserved. |

ESP-IDF itself bundles further components, among them FreeRTOS (MIT), lwIP (BSD-3-Clause),
Mbed TLS (Apache-2.0), wpa_supplicant (BSD-3-Clause), newlib (BSD-style licences) and, in
Workshop Cardputer, Mozilla's CA certificate bundle (MPL-2.0). Their full list and notices
are in ESP-IDF's
[Copyrights and Licenses](https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32s3/COPYRIGHT.html).

## On the website

- [esptool-js](https://github.com/espressif/esptool-js) 0.7.0, Apache-2.0, Espressif Systems:
  the flasher loads it from jsDelivr.
- The simulator and the preset editor's synth are built with
  [Emscripten](https://github.com/emscripten-core/emscripten), whose runtime and C/C++
  libraries (MIT, and Apache-2.0 with LLVM exceptions) are compiled into them.

## Data and media

- `midi/devices/`: CC BY-SA 4.0, from [pencilresearch/midi](https://github.com/pencilresearch/midi)
  and written for this project; `midi/LICENSE.txt` has the sources.
- `demos/samples/demo/`: public domain and CC0 recordings from Wikimedia Commons;
  `demos/samples/demo/CREDITS.txt` names each one.
- `firmware/components/clack/assets/samples.bin`, which Clackputer's image contains: made from
  the recordings in [button-sounds](https://github.com/joshwcomeau/button-sounds), MIT,
  Copyright (c) 2026-present Josh Comeau.

## Licence texts

### MIT (TinyUSB, M5GFX, esp_littlefs, button-sounds)

> Permission is hereby granted, free of charge, to any person obtaining a copy of this
> software and associated documentation files (the "Software"), to deal in the Software
> without restriction, including without limitation the rights to use, copy, modify, merge,
> publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons
> to whom the Software is furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or
> substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED,
> INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR
> PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE
> FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
> OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
> DEALINGS IN THE SOFTWARE.

### BSD-3-Clause (littlefs, BMI270 config file)

> Redistribution and use in source and binary forms, with or without modification, are
> permitted provided that the following conditions are met:
>
> 1. Redistributions of source code must retain the above copyright notice, this list of
>    conditions and the following disclaimer.
> 2. Redistributions in binary form must reproduce the above copyright notice, this list of
>    conditions and the following disclaimer in the documentation and/or other materials
>    provided with the distribution.
> 3. Neither the name of the copyright holder nor the names of its contributors may be used
>    to endorse or promote products derived from this software without specific prior
>    written permission.
>
> THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS
> OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
> MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
> COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
> EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
> SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
> HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
> TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
> SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

### Apache-2.0 (ESP-IDF, esp_tinyusb, Mbed TLS, esptool-js)

The full text is at <https://www.apache.org/licenses/LICENSE-2.0>, and in each project's
repository.
