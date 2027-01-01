AudioFixup Changelog
=============================

#### v1.5.2
- Added codec ID spoofing support to `AppleGFXHDA`.

#### v1.5.1
- Added vendor ID spoofing support to `IOHDAControllerSpoofedID` device property.

#### v1.5.0
- Added codec ID spoofing through the `IOHDACodecSpoofedID` device property.
- Added controller ID spoofing through the `IOHDAControllerSpoofedID` device property.

#### v1.4.0
- Added audio layout and platform injection through `Layout` and `Platform` device properties.
- Added configurable binary patching for Apple audio kexts through `Patches` device property.
- Added support for executing HDA verb sequences during system wake.
- Updated supported macOS versions to Big Sur (11) through Tahoe (26).

#### v1.3.0
- Added `AudioFixupFriend`, an optional companion codeless kext that provides hardware-specific event configuration to AudioFixup.
- Added `IOAudioEvents` documentation for configuring HDA verb command sequences in response to audio device events.
- Changed `afg-delay` and `audio-port#-delay` configuration units from microseconds to milliseconds.

#### v1.2.1
- Remove the `afg-codec` configuration property.
- Automatically identify analog codecs using PCI vendor IDs.
- Avoid unnecessary AFG operations on digital codecs.

#### v1.2.0
- Added `afg-force` device property.
- Migrated AFG and display_change_handler configuration from boot arguments to device properties:
  - `afgondelay` -> `afg-delay`
  - `afgrecovery` -> `afg-recovery`
  - `afgcodec` -> `afg-codec`
  - `afgnode` -> `afg-node`
  - `displaychangedelay` (global) -> `audio-port#-delay` (per-port)

#### v1.1.0
- Renamed `audio-port#-codec-info` to `audio-port#-info`.
- Added byte-offset configuration properties for `audio-codec-info`:
  - `audio-port#-adr` — configure the `Codec Address` byte.
  - `audio-port#-afg` — configure the `Audio Function Group` byte.
  - `audio-port#-pin` — configure the `Digital Pin` byte.
  - `audio-port#-end` — configure the `Active Display Endpoint` byte.
- Added `afgnode` to select the AFG node ID used by `afgondelay` and `afgrecovery` (default: 1).

#### v1.0.0
- Initial release
