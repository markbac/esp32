workspace "MeshLens C5 probe" "The C4 model of the MeshLens portable probe firmware for the Waveshare ESP32-C5-Touch-LCD-2.8." {

    !identifiers hierarchical

    model {
        user = person "Home user" "Carries the probe around the house, reads its screen and changes its settings."
        developer = person "Developer" "Builds and flashes the firmware, and drives the probe over USB serial for tests and screenshots."

        meshlens = softwareSystem "MeshLens" "Windows tray app and web UI that diagnoses the home network. Finds, adopts and reads the probes." "External"
        mesh = softwareSystem "Home Wi-Fi mesh" "ASUS AiMesh router and nodes on 2.4 and 5 GHz. The probe joins it and watches it." "External"
        zigbee = softwareSystem "Zigbee and Thread networks" "Smart-home networks on IEEE 802.15.4: coordinators, routers and sleepy devices." "External"
        bluetooth = softwareSystem "Bluetooth LE devices" "Phones, headphones, beacons, sensors and trackers that advertise nearby." "External"
        neighbours = softwareSystem "Neighbouring Wi-Fi" "Other people's access points and devices in radio range." "External"
        internet = softwareSystem "Internet services" "NTP for the clock, Cloudflare and public DNS for the speed test." "External"

        probe = softwareSystem "C5 probe" "A hand-held Wi-Fi, Bluetooth LE and Zigbee / Thread scanner and attack detector with a touch screen and a JSON API." {
            firmware = container "Probe firmware" "The application: drives the screen, the radios and the sensors, keeps the observations and serves the API." "C++17, Arduino-ESP32 3.3 on ESP-IDF 5.5, FreeRTOS" {
                board = component "Board" "ST7789 LCD over SPI, CST3530 touch, CH32V003 IO expander (resets, backlight, battery ADC), QMI8658 IMU and SHTC3 climate sensor over I2C." "SPI, I2C"
                settings = component "Settings" "The saved settings: Wi-Fi network, radio mode, Bluetooth on or off, brightness, screen timeout, rotation." "Preferences (NVS)"
                net = component "Network" "Joins the saved network on both bands, keeps it joined, rejoins after channel hopping." "WiFi station"
                sensors = component "Sensors" "Samples motion at 10 Hz (gravity, movement) and climate and battery every 10 s." "C++"
                display = component "Display" "The frame buffer in PSRAM, orientation from gravity, backlight and dimming, screen dumps." "Adafruit GFX canvas"
                input = component "Input" "Turns touches into taps and drags in screen coordinates for the current rotation." "C++"
                console = component "Serial console" "Commands for status, scans, taps, rotation, radio mode and Wi-Fi provisioning." "USB Serial/JTAG"
                radio = component "Radio policy" "Decides each loop what Wi-Fi scans, the monitor, Bluetooth and 802.15.4 may do, from the mode and the visible page." "C++"
                wifiScan = component "Wi-Fi scanner" "Scans both bands; keeps every access point with its security, standards and a signal history." "esp_wifi scan"
                air = component "Air monitor" "Promiscuous mode: client devices, probe requests, beacon security, hidden names, and the attack alerts." "esp_wifi promiscuous"
                ble = component "Bluetooth scanner" "Passive and active scans; classifies devices and trackers; samples one device for the finder." "NimBLE"
                zb = component "802.15.4 scanner" "Channel energy, beacon requests and beacons per channel; the live sniffer of one channel." "esp_ieee802154"
                api = component "Probe service" "Identity, mDNS and UDP discovery, adoption with a code on screen, and the JSON API." "WebServer, ArduinoJson, ESPmDNS"
                ui = component "UI kit" "Layout, chips, headers, rows, icons, sparklines, and a sub-canvas for shared pages." "U8g2 fonts"
                keyboard = component "Keyboard" "Full-screen on-screen keyboard for network names and passwords." "C++"
                app = component "App" "The tab bar, the alert banner, page dispatch, and the frame loop." "C++"
                pages = component "Pages" "The six tabs: WI-FI, DEVICES, ZIGBEE, BT, ALERTS and SETUP, each a Page record of callbacks." "C++"
                wifiDiag = component "wifi_diag" "LINK, CHANNELS and SPEED pages shared with the C6 clock: connection, channel crowding, ping, DNS and download tests." "C++ library"
            }
            nvs = container "Settings store" "Saved settings and the MeshLens token and placement." "NVS partition in flash" "Store"
            screenTool = container "Screen tool" "Taps the screen, dumps the frame buffer and saves it as a PNG, over the serial port." "Python 3, pyserial, Pillow" "Tool"
        }

        user -> probe.firmware.pages "Taps, drags and reads" "Touch screen"
        developer -> probe.screenTool "Runs" "Command line"
        probe.screenTool -> probe.firmware.console "Sends commands, reads frames" "USB serial, 115200"
        meshlens -> probe.firmware.api "Discovers, adopts and reads" "mDNS, UDP 47800, HTTP JSON"
        probe.firmware.api -> meshlens "Announces itself to" "mDNS _hndprobe._tcp, UDP broadcast to 47800"

        probe.firmware.net -> mesh "Joins" "Wi-Fi station, WPA2/WPA3"
        probe.firmware.wifiScan -> mesh "Scans" "802.11 scan"
        probe.firmware.wifiScan -> neighbours "Scans" "802.11 scan"
        probe.firmware.air -> mesh "Listens to the headers of" "802.11 promiscuous"
        probe.firmware.air -> neighbours "Listens to the headers of" "802.11 promiscuous"
        probe.firmware.ble -> bluetooth "Listens to adverts of" "BLE scan"
        probe.firmware.zb -> zigbee "Measures, sends beacon requests to, and listens to" "IEEE 802.15.4"
        probe.firmware.wifiDiag -> internet "Pings, resolves names and downloads from" "ICMP, DNS, HTTPS"
        probe.firmware.net -> internet "Sets the clock from" "NTP"

        probe.firmware.app -> probe.firmware.pages "Draws and routes input to"
        probe.firmware.app -> probe.firmware.radio "Applies the visible page's radio demand with"
        probe.firmware.app -> probe.firmware.display "Pushes frames with"
        probe.firmware.input -> probe.firmware.app "Delivers taps and drags to"
        probe.firmware.input -> probe.firmware.board "Reads touches from" "I2C"
        probe.firmware.pages -> probe.firmware.ui "Draws with"
        probe.firmware.pages -> probe.firmware.keyboard "Asks for text with"
        probe.firmware.pages -> probe.firmware.wifiDiag "Shows LINK, CHANNELS and SPEED with"
        probe.firmware.pages -> probe.firmware.wifiScan "Lists access points from"
        probe.firmware.pages -> probe.firmware.air "Lists devices, probes and alerts from"
        probe.firmware.pages -> probe.firmware.ble "Lists and finds devices with"
        probe.firmware.pages -> probe.firmware.zb "Scans and sniffs with"
        probe.firmware.pages -> probe.firmware.settings "Changes settings in"
        probe.firmware.pages -> probe.firmware.net "Joins networks with"
        probe.firmware.radio -> probe.firmware.wifiScan "Pauses and paces"
        probe.firmware.radio -> probe.firmware.air "Turns on and off"
        probe.firmware.radio -> probe.firmware.ble "Pauses, enables, sets the scan mode of"
        probe.firmware.radio -> probe.firmware.zb "Sets the priority of, stops"
        probe.firmware.radio -> probe.firmware.settings "Reads the mode from"
        probe.firmware.air -> probe.firmware.wifiScan "Compares beacons with the scan of"
        probe.firmware.ble -> probe.firmware.air "Raises tracker alerts in"
        probe.firmware.display -> probe.firmware.board "Sends frames and sets the backlight with" "SPI, I2C"
        probe.firmware.display -> probe.firmware.sensors "Reads gravity from"
        probe.firmware.sensors -> probe.firmware.board "Reads motion, climate and battery from" "I2C"
        probe.firmware.net -> probe.firmware.settings "Reads the network from"
        probe.firmware.settings -> probe.nvs "Saves to and loads from" "NVS"
        probe.firmware.api -> probe.nvs "Keeps the token and placement in" "NVS"
        probe.firmware.api -> probe.firmware.wifiScan "Reports"
        probe.firmware.api -> probe.firmware.air "Reports"
        probe.firmware.api -> probe.firmware.ble "Reports"
        probe.firmware.api -> probe.firmware.zb "Reports and starts scans and sniffs of"
        probe.firmware.console -> probe.firmware.app "Taps and drags with"
        probe.firmware.console -> probe.firmware.display "Dumps frames with"
        probe.firmware.console -> probe.firmware.net "Provisions networks with"

        home = deploymentEnvironment "Home" {
            deploymentNode "Windows PC" "The MeshLens computer, wired to the router." "Windows 11" {
                softwareSystemInstance meshlens
            }
            deploymentNode "Developer PC" "Builds and flashes the firmware." "Windows 11, PlatformIO, esptool" {
                containerInstance probe.screenTool
            }
            deploymentNode "Waveshare ESP32-C5-Touch-LCD-2.8" "The probe: 2.8 inch 240x320 touch screen, IMU, climate sensor, LiPo battery." "Board" {
                deploymentNode "ESP32-C5-WROOM-1-N32R8" "RISC-V at 240 MHz, Wi-Fi 6 on 2.4 and 5 GHz, Bluetooth 5 LE, IEEE 802.15.4, 32 MB flash, 8 MB PSRAM." "Module" {
                    deploymentNode "App partition" "6.5 MB OTA slot in the 16 MB layout." "Flash" {
                        containerInstance probe.firmware
                    }
                    deploymentNode "NVS partition" "20 KB at 0x9000." "Flash" {
                        containerInstance probe.nvs
                    }
                }
            }
            deploymentNode "ASUS AiMesh" "Router and nodes." "Wi-Fi 6E mesh" {
                softwareSystemInstance mesh
            }
        }
    }

    views {
        systemContext probe "SystemContext" "The probe, the people who use it and everything it listens to." {
            include *
            autoLayout lr
        }
        container probe "Containers" "What the probe system is made of." {
            include *
            autoLayout lr
        }
        component probe.firmware "Components" "The modules of the firmware." {
            include *
            autoLayout tb
        }
        component probe.firmware "UiComponents" "The screen side of the firmware: from touch to frame." {
            include user probe.firmware.app probe.firmware.pages probe.firmware.ui probe.firmware.keyboard probe.firmware.wifiDiag probe.firmware.input probe.firmware.display probe.firmware.sensors probe.firmware.board probe.firmware.console probe.firmware.radio probe.firmware.settings
            autoLayout lr
        }
        component probe.firmware "RadioComponents" "The radio side of the firmware: who listens to what, and who decides." {
            include probe.firmware.radio probe.firmware.wifiScan probe.firmware.air probe.firmware.ble probe.firmware.zb probe.firmware.net probe.firmware.api probe.firmware.settings mesh neighbours bluetooth zigbee meshlens internet
            autoLayout lr
        }
        dynamic probe.firmware "Boot" "What happens from power-on to the first frame." {
            probe.firmware.display -> probe.firmware.board "Draws the splash screen"
            probe.firmware.net -> probe.firmware.settings "Reads the saved network"
            probe.firmware.net -> mesh "Joins (both bands, strongest unit)"
            probe.firmware.zb -> zigbee "Enables 802.15.4, then puts it to sleep"
            probe.firmware.api -> meshlens "Announces itself (mDNS, UDP 47800)"
            probe.firmware.app -> probe.firmware.pages "Opens WI-FI > LINK"
            autoLayout lr
        }
        dynamic probe.firmware "Adoption" "How MeshLens adopts a probe with a code shown on its screen." {
            meshlens -> probe.firmware.api "POST /api/adopt"
            probe.firmware.app -> probe.firmware.pages "Opens SETUP > PROBE with the 6-digit code"
            user -> probe.firmware.pages "Reads the code"
            meshlens -> probe.firmware.api "POST /api/adopt/confirm with the code"
            probe.firmware.api -> probe.nvs "Saves the token"
            autoLayout lr
        }
        dynamic probe.firmware "RemoteSniff" "How MeshLens asks for the devices on a Zigbee channel." {
            meshlens -> probe.firmware.api "POST /api/zigbee/sniff {channel: 15}"
            probe.firmware.api -> probe.firmware.zb "sniffStart(15, 60 s)"
            probe.firmware.zb -> zigbee "Listens in bursts (Both mode)"
            meshlens -> probe.firmware.api "GET /api/zigbee/devices.json"
            autoLayout lr
        }
        deployment * home "Deployment" "Where the probe and its partners run at home." {
            include *
            autoLayout lr
        }
        styles {
            element "Person" {
                shape person
                background #0b4f8a
                color #ffffff
            }
            element "Software System" {
                background #1168bd
                color #ffffff
            }
            element "External" {
                background #8a8a8a
                color #ffffff
            }
            element "Container" {
                background #438dd5
                color #ffffff
            }
            element "Component" {
                background #85bbf0
                color #000000
            }
            element "Store" {
                shape cylinder
            }
            element "Tool" {
                shape roundedbox
            }
        }
    }
}
