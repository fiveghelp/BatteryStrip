# BatteryStrip

**English** · [Русский](README.ru.md)

BatteryStrip shows the battery levels of your mouse, headset, and keyboard on the Windows taskbar. It checks once a minute. A lightning bolt appears next to the percentage when the device reports that it is charging.

![Windows taskbar showing battery percentages for a mouse, headset, and keyboard](docs/images/taskbar.png)

**[Download the Windows x64 installer](https://github.com/fiveghelp/BatteryStrip/releases/latest/download/BatteryStrip-Setup.exe)** · [Download the portable BatteryStrip.exe](https://github.com/fiveghelp/BatteryStrip/releases/latest/download/BatteryStrip.exe)

## Installation

Run **BatteryStrip-Setup.exe** and confirm the installation. BatteryStrip appears on the taskbar and starts automatically when you sign in to Windows. You can install it without administrator rights. For a portable setup, download and run **BatteryStrip.exe**.

## Choosing devices and setting alerts

Right-click the battery percentages, choose a category, and select a device. The app menus are in Russian.

![BatteryStrip menu showing a mouse, headset, and keyboard](docs/images/menu.png)

- **Pin to taskbar** (*Закрепить на панели*) keeps that device on the taskbar. You can still see the other devices in the menu. If the pinned device disconnects, a dash appears until it reconnects.
- **Notify below 10%** (*Уведомлять ниже 10%*) sets the low-battery threshold for that device. Choose a preset or enter a number from 1 to 100. With a threshold of 20%, for example, Windows notifies you the first time the device reports a level below 20%.
- **Select automatically** (*Выбирать автоматически*) restores automatic selection for that category. Alerts also work for unpinned devices. Windows sends a separate notification when a device reaches 100% after reporting a lower level.

![Device submenu with options to pin a device and choose its low-battery threshold](docs/images/threshold.png)

## Compatibility

Tested on Windows 11 x64 with a Pulsar mouse, a Logitech PRO X 2 LIGHTSPEED headset, and a QK80 MK2 keyboard. If the taskbar cannot display the indicators or runs out of room, open the menu from the BatteryStrip icon in the notification area.

| Device | Examples of models and connections |
| --- | --- |
| Mice | Selected Pulsar, WLmouse Beast X, Razer Viper and Basilisk, Logitech HID++, VGN Dragonfly 4K, VXE R1, ATK X1 Pro, Scyrox, MCHOSE, and Attack Shark R1 / X6 models |
| Keyboards | Logitech HID++, Razer BlackWidow and DeathStalker, ATK V75X, VGN and VXE models with compatible receivers, Attack Shark X98, AJAZZ AK820 Max Plus |
| Headsets | Logitech PRO X 2 LIGHTSPEED, Corsair VOID Elite Wireless, HyperX Cloud Alpha 2, MCHOSE V9 Turbo+ and X9, ATK Mercury I / M1 with receiver revision 0005 and headset firmware 0007 |

Other devices can report their battery level through Windows, standard HID reports, or the Bluetooth LE Battery Service. Support depends on the model, receiver, and firmware. Some devices report only a percentage. For others, Windows provides the last known reading. The device menu shows the source of the reading. If Windows assigns separate IDs to the USB cable connection and the wireless receiver, each connection can have its own settings.

**QK80 MK2 over USB.** Choose **Получить заряд QK80 по USB…** (Read QK80 battery level over USB) and press **Fn + Space** in the window that opens. If you have remapped the keyboard, press the key assigned to **Info**. BatteryStrip keeps this manual reading for up to 15 minutes.

## Building from source

Install Visual Studio 2022 or Build Tools with the **Desktop development with C++** workload and the Windows SDK. Open the **x64 Native Tools Command Prompt for VS 2022** and switch to the repository root.

```bat
build.cmd
build.cmd test
installer\build.cmd
```

The executable and installer are written to the `build` directory.

The device readers draw on published protocol descriptions and hardware test results from these projects. [HaloBattery](https://github.com/HeyOkay/HaloBattery) · [Solaar](https://github.com/pwr-Solaar/Solaar) · [OpenRazer](https://github.com/openrazer/openrazer) · [WLMouseHub](https://github.com/ARTJ1/WLMouseHub) · [Joule](https://github.com/DillanCidral/Joule)
