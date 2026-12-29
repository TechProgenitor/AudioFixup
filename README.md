AudioFixup
===================

A macOS kernel extension that enables native audio for unsupported codecs.

### Features
- Inject audio layout and platform configurations.
- Apply configurable binary patches to Apple audio kexts.
- Delay and defer D0 power state transitions for the AFG node.
- Execute configurable HDA verb sequences in response to audio device events and system events.
- Configure HDMI and DisplayPort audio codec information.
- Delay display change handling to give GPU audio codecs time to initialize.

### Compatibility
Designed for macOS Big Sur (11) through macOS Tahoe (26).

### Installation

1) Copy `AudioFixup.kext` to the `Kexts` folder on your bootloader's EFI partition.
2) Add `AudioFixup.kext` to the `Kernel -> Add` section of your `config.plist` after Lilu.

Example OpenCore entry:

```xml
<dict>
    <key>Arch</key>
    <string>x86_64</string>
    <key>BundlePath</key>
    <string>AudioFixup.kext</string>
    <key>Comment</key>
    <string>AudioFixup</string>
    <key>Enabled</key>
    <true/>
    <key>ExecutablePath</key>
    <string>Contents/MacOS/AudioFixup</string>
    <key>MaxKernel</key>
    <string>25.99.99</string>
    <key>MinKernel</key>
    <string>20.0.0</string>
    <key>PlistPath</key>
    <string>Contents/Info.plist</string>
</dict>
```

### Device Properties
The following properties can be configured for the `IGPU` and/or `GFX#` device(s) in your `config.plist`.

| Property             | Type       | Description |
| -------------------- | ---------- |-------------|
| `audio-patch-enable` | Boolean    | Enable the audio patching mechanism. |
| `audio-port#-delay`  | Integer    | Configure the delay in milliseconds after a hotplug event before handling a display change on the specified port. |
| `audio-port#-info`   | Data       | Set the `audio-codec-info` device property for a given `port-number` when hotplugged to a specified value. This property takes precedence over the individual byte-configuration properties. When it is specified, the individual byte properties below are ignored. |
| `audio-port#-adr`    | Integer    | Set the `Codec Address` byte for a given `port-number` when hotplugged to a specified value. |
| `audio-port#-afg`    | Integer    | Set the `Audio Function Group` byte for a given `port-number` when hotplugged to a specified value. |
| `audio-port#-pin`    | Integer    | Set the `Digital Pin` byte for a given `port-number` when hotplugged to a specified value. |
| `audio-port#-end`    | Integer    | Set the `Active Display Endpoint` byte for a given `port-number` when hotplugged to a specified value. |

The following properties can be configured for the `HDAS` or `HDEF` device in your `config.plist`.

| Property       | Type    | Description                                                                                                                                                     |
| -------------- | ------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `afg-delay`    | Integer | Configure the delay in milliseconds before the AFG power state is set to D0.                                                                                    |
| `afg-recovery` | Boolean | Restore the AFG power state to D0 after it enters a lower power state.                                                                                          |
| `afg-force`    | Boolean | Force the AFG node to reinitialize when an audio output change is detected. Useful for DAW users who lose sound when switching between headphones and speakers. |
| `afg-node`     | Data    | Select the AFG node ID used for the `afg-delay` and `afg-recovery` device properties (default: 1). The value is one byte of data in little-endian order.        |

### Boot Arguments

| Argument           | Type    | Description   |
| ------------------ | ------- | ------------- |
| `audio-codec-info` | Integer | Apple boot-arg which sets the `audio-codec-info` device property on all hotplugged ports to a specified value. This argument takes precedence over the `audio-port#-info` property. When it is specified, the `audio-port#-info` property is ignored.|
| `-afbeta`          | None    | Enable AudioFixup on unsupported macOS versions (26 and below are enabled by default) |
| `-afdbg`           | None    | Enable debug printing (available in DEBUG binaries) |
| `-afoff`           | None    | Disable AudioFixup |

## AudioFixupFriend
[AudioFixupFriend](https://github.com/TechProgenitor/AudioFixup/tree/main/AudioFixupFriend.kext) is an optional companion codeless kernel extension that provides hardware-specific event configuration to AudioFixup. AudioFixupFriend separates hardware-specific configuration from AudioFixup's runtime implementation, allowing developers to create and distribute their own configurations without modifying the main project.

### Installation

1. Copy `AudioFixupFriend.kext` to the `Kexts` folder on your bootloader's EFI partition.
2. Add `AudioFixupFriend.kext` to the `Kernel -> Add` section of your `config.plist`.

Example OpenCore entry:

```xml
<dict>
    <key>Arch</key>
    <string>x86_64</string>
    <key>BundlePath</key>
    <string>AudioFixupFriend.kext</string>
    <key>Comment</key>
    <string>AudioFixupFriend</string>
    <key>Enabled</key>
    <true/>
    <key>ExecutablePath</key>
    <string></string>
    <key>MaxKernel</key>
    <string>25.99.99</string>
    <key>MinKernel</key>
    <string>20.0.0</string>
    <key>PlistPath</key>
    <string>Contents/Info.plist</string>
</dict>
```

### Layout and Platform Injection
AudioFixup supports injecting audio layout and platform configurations through the `Layout` and `Platform` IORegistry properties. The contents of these dictionaries use the same structure as the corresponding `layout#.xml.zlib` and `Platforms.xml.zlib` resources found in AppleHDA.

### Codec and Controller ID Spoofing

AudioFixup supports configurable codec and audio controller ID spoofing through IORegistry properties. This allows AppleHDA to recognize hardware using an alternate ID without requiring users to create custom binary patches.

#### Codec ID Spoofing

The `IOHDACodecSpoofedID` property allows you to override the codec ID passed to Apple's HDA function-group and widget factories.

The property must be injected into the corresponding `IOHDACodecDevice` through an IOKit personality.

**Example: Spoof Realtek ALC215 as ALC262**

```xml
<key>Spoof ALC215 as ALC262</key>
<dict>
    <key>CFBundleIdentifier</key>
    <string>com.apple.driver.AppleUSBHostMergeProperties</string>
    <key>IOClass</key>
    <string>AppleUSBHostMergeProperties</string>
    <key>IOProbeScore</key>
    <integer>5000</integer>
    <key>IOPropertyMatch</key>
    <dict>
        <key>IOHDACodecVendorID</key>
        <integer>283902485</integer>
    </dict>
    <key>IOProviderClass</key>
    <string>IOHDACodecDevice</string>
    <key>IOProviderMergeProperties</key>
    <dict>
        <key>IOHDACodecSpoofedID</key>
        <integer>283902562</integer>
    </dict>
</dict>
```

The codec spoofing property uses a 32-bit integer containing the vendor ID in the upper 16 bits and the device ID in the lower 16 bits.

For example, `0x10EC0215` represents Realtek vendor ID `0x10EC` and device ID `0x0215`.

#### Controller ID Spoofing

The `IOHDAControllerSpoofedID` property allows you to override the HDA controller ID read by AppleHDAController.

The property must be injected into the HDEF device through an IOKit personality.

**Example: Spoof Intel controller device ID 06C8 as A170**

```xml
<key>Spoof 06C8 as A170</key>
<dict>
    <key>CFBundleIdentifier</key>
    <string>com.apple.driver.AppleUSBHostMergeProperties</string>
    <key>IOClass</key>
    <string>AppleUSBHostMergeProperties</string>
    <key>IOProbeScore</key>
    <integer>5000</integer>
    <key>IONameMatch</key>
    <string>HDEF</string>
    <key>IOPropertyMatch</key>
    <dict>
        <key>vendor-id</key>
        <data>hoAAAA==</data>
        <key>device-id</key>
        <data>yAYAAA==</data>
    </dict>
    <key>IOProviderClass</key>
    <string>IOPCIDevice</string>
    <key>IOProviderMergeProperties</key>
    <dict>
        <key>IOHDAControllerSpoofedID</key>
        <integer>2156306800</integer>
    </dict>
</dict>
```

The controller spoofing property uses a 32-bit integer containing the vendor ID in the upper 16 bits and the device ID in the lower 16 bits.

For example, `0x8086A170` represents Intel vendor ID `0x8086` and device ID `0xA170`.

**Note:** AudioFixup currently uses the lower 16 bits to override the controller device ID. The vendor ID remains unchanged.

### Binary Patching
AudioFixup supports configurable binary patching of the following kexts:

- `AppleHDA`
- `AppleHDAPlatformDriver`
- `AppleHDAController`
- `AppleGFXHDA`
- `IOHDAFamily`

Patches are configured through the `Patches` array in the built-in analog audio controller's IORegistry properties. Each entry defines a binary find-and-replace operation and its optional kernel version constraints.

| Property | Type | Description |
| -------- | ---- | ----------- |
| `Name` | String | Target kext name |
| `Find` | Data | Byte sequence to locate |
| `Replace` | Data | Replacement byte sequence |
| `Count` | Integer | Number of occurrences to patch |
| `MinKernel` | Integer | Optional minimum kernel version |
| `MaxKernel` | Integer | Optional maximum kernel version |

`Find` and `Replace` must contain byte sequences of equal length. Kernel version constraints allow patches to be applied only within the specified range.

### IOAudioEvents
AudioFixup supports configurable HDA verb execution in response to audio device events and system events. Events are configured through the `IOAudioEvents` property dictionary provided by `AudioFixupFriend`.

#### Supported Devices
The `Devices` dictionary defines the audio devices and their corresponding insertion and removal event configurations.

| Device         | Type       | Description                   |
| -------------- | ---------- | ----------------------------- |
| `LineOut`      | Dictionary | Line-level audio output       |
| `Speaker`      | Dictionary | Internal or external speakers |
| `Headphone`    | Dictionary | Headphone output              |
| `SPDIFOut`     | Dictionary | Digital audio output          |
| `LineIn`       | Dictionary | Line-level audio input        |
| `MicIn`        | Dictionary | Microphone input              |
| `SPDIFIn`      | Dictionary | Digital audio input           |
| `Headphone2`   | Dictionary | Secondary headphone output    |
| `ExternalMic`  | Dictionary | External microphone           |
| `ExternalMic2` | Dictionary | Secondary external microphone |

#### Supported Device Events
Each device can define separate event arrays for insertion and removal, allowing different command sequences to execute depending on the device's connection state.

| Event       | Type  | Description                          |
| ----------- | ----- | ------------------------------------ |
| `Inserted`  | Array | Executed when the device is inserted |
| `Extracted` | Array | Executed when the device is removed  |

#### Supported System Events
The `System` dictionary defines event sequences triggered by system-level events.

| Event  | Type  | Description                               |
| ------ | ----- | ----------------------------------------- |
| `Wake` | Array | Executed when the system wakes from sleep |

#### Event Properties
Each event is configured as an array of dictionaries, with each dictionary defining an individual command and its optional properties.

| Property  | Type    | Description                                         |
| --------- | ------- | --------------------------------------------------- |
| `Command` | Data    | Four-byte HDA verb command                          |
| `Delay`   | Integer | Delay before executing the command, in milliseconds |
| `Comment` | String  | Optional description of the command                 |

## Downloads
Available on the [releases](https://github.com/TechProgenitor/AudioFixup/releases) page.

## Credits
- [Apple](https://www.apple.com) for macOS  
- [vit9696](https://github.com/vit9696) for [Lilu](https://github.com/acidanthera/Lilu)
- [TechProgenitor](https://github.com/TechProgenitor/) for writing the software and maintaining it
