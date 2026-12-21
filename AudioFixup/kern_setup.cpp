//
//  kern_setup.cpp
//  AudioFixup
//
//  Copyright © 2026 TechProgenitor. All rights reserved.
//

#include "kern_setup.hpp"
#include <Headers/kern_api.hpp>
#include <Headers/kern_devinfo.hpp>

static const char *AppleHDA = "com.apple.driver.AppleHDA";
static const char *AppleHDAPlatformDriver = "com.apple.driver.AppleHDAPlatformDriver";
static const char *AppleHDAController = "com.apple.driver.AppleHDAController";
static const char *AppleGFXHDA = "com.apple.driver.AppleGFXHDA";
static const char *IOHDAFamily = "com.apple.iokit.IOHDAFamily";

static const char *AppleHDAPath[] {"/System/Library/Extensions/AppleHDA.kext/Contents/MacOS/AppleHDA"};
static const char *AppleHDAPlatformDriverPath[] {"/System/Library/Extensions/AppleHDA.kext/Contents/PlugIns/AppleHDAPlatformDriver.kext/Contents/MacOS/AppleHDAPlatformDriver"};
static const char *AppleHDAControllerPath[] {"/System/Library/Extensions/AppleHDA.kext/Contents/PlugIns/AppleHDAController.kext/Contents/MacOS/AppleHDAController"};
static const char *AppleGFXHDAPath[] {"/System/Library/Extensions/AppleGFXHDA.kext/Contents/MacOS/AppleGFXHDA"};
static const char *IOHDAFamilyPath[] {"/System/Library/Extensions/AppleHDA.kext/Contents/PlugIns/IOHDAFamily.kext/Contents/MacOS/IOHDAFamily"};

KernelPatcher::KextInfo ADDPR(kextList)[] {
    { AppleHDA, AppleHDAPath, 1, {false, true}, {true}, KernelPatcher::KextInfo::Unloaded },
    { AppleHDAPlatformDriver, AppleHDAPlatformDriverPath, 1, {false, false}, {}, KernelPatcher::KextInfo::Unloaded },
    { AppleHDAController, AppleHDAControllerPath, 1, {false, false}, {}, KernelPatcher::KextInfo::Unloaded },
    { AppleGFXHDA, AppleGFXHDAPath, 1, {false, false}, {}, KernelPatcher::KextInfo::Unloaded },
    { IOHDAFamily, IOHDAFamilyPath, 1, {false, false}, {}, KernelPatcher::KextInfo::Unloaded },
};

struct KextName {
    const char *name;
    const char *id;
};

static const KextName kextNames[] {
    {"AppleHDA", AppleHDA},
    {"AppleHDAPlatformDriver", AppleHDAPlatformDriver},
    {"AppleHDAController", AppleHDAController},
    {"AppleGFXHDA", AppleGFXHDA},
    {"IOHDAFamily", IOHDAFamily}
};

AUDIOFIXUP *AUDIOFIXUP::callbackAudio;

void AUDIOFIXUP::init() {
	callbackAudio = this;
    
    lilu.onPatcherLoadForce(
        [](void *user, KernelPatcher &patcher) {
            static_cast<AUDIOFIXUP *>(user)->renameAudioDevices();
        }, this);
    
    cdi.init();
    dcd.init();
    wak.init();
    
    lilu.onKextLoadForce(ADDPR(kextList), arrsize(ADDPR(kextList)),
    [](void *user, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
        static_cast<AUDIOFIXUP *>(user)->applyPatches(patcher, index, address, size);
    }, this);
}

void AUDIOFIXUP::deinit() {
	cdi.deinit();
    dcd.deinit();
    wak.deinit();
}

void AUDIOFIXUP::renameAudioDevices() {
    auto deviceInfo = DeviceInfo::create();

    if (deviceInfo) {
        // Rename built-in analog audio controller to HDEF.
        if (deviceInfo->audioBuiltinAnalog)
            WIOKit::renameDevice(deviceInfo->audioBuiltinAnalog, "HDEF");

        // Rename built-in digital audio controller to HDAU.
        if (deviceInfo->audioBuiltinDigital)
            WIOKit::renameDevice(deviceInfo->audioBuiltinDigital, "HDAU");

        // Rename discrete GPU audio controllers to HDAU.
        for (size_t i = 0; i < deviceInfo->videoExternal.size(); i++) {
            auto audio = deviceInfo->videoExternal[i].audio;
            if (audio)
                WIOKit::renameDevice(audio, "HDAU");
        }

        DeviceInfo::deleter(deviceInfo);
    }
}

void AUDIOFIXUP::applyPatches(KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
    // Determine which kext index called this callback.
    for (size_t k = 0; k < arrsize(ADDPR(kextList)); k++) {
        if (ADDPR(kextList)[k].loadIndex == index) {
            
            // Based on the kext index get the kext id.
            const char *kextID = ADDPR(kextList)[k].id;
            
            // Retrieve information about the built-in audio controller.
            auto deviceInfo = DeviceInfo::create();
            if (deviceInfo) {
                auto hdef = deviceInfo->audioBuiltinAnalog;
                if (hdef) {
                    
                    // Retrieve the Patches property.
                    auto patches = OSDynamicCast(OSArray, hdef->getProperty("Patches"));
                        
                    // Check if the Patches property was retrieved.
                    if (patches) {
                        for (unsigned int p = 0; p < patches->getCount(); p++) {
                            // Retrieve pointer to the current patch.
                            auto patch = OSDynamicCast(OSDictionary, patches->getObject(p));
                            if (patch) {
                                // Retrieve the name of the kext to target with the patch
                                auto kextName = OSDynamicCast(OSString, patch->getObject("Name"));
                                if (!kextName) continue;
                                
                                const char *name = kextName->getCStringNoCopy();
                                if (!name) continue;

                                const char *targetKext = nullptr;
                                
                                // Determine if the target kext is something
                                // AudioFixup supports patching and get the
                                // CFBundleIdentifier string for it
                                for (size_t n = 0; n < arrsize(kextNames); n++) {
                                    if (strcmp(name, kextNames[n].name) == 0) {
                                        targetKext = kextNames[n].id;
                                        break;
                                    }
                                }
                                
                                // Determine if the CFBundleIdentifier string
                                // matches that of the currently loaded kext
                                if (!targetKext || strcmp(targetKext, kextID) != 0) continue;

                                // This patch targets the currently loading kext.
                                
                                // Retrieve kernel version constraints.
                                auto minKernel = OSDynamicCast(OSNumber, patch->getObject("MinKernel"));
                                auto maxKernel = OSDynamicCast(OSNumber, patch->getObject("MaxKernel"));

                                // Check minimum kernel version.
                                if (minKernel && getKernelVersion() < minKernel->unsigned32BitValue()) continue;

                                // Check maximum kernel version.
                                if (maxKernel && getKernelVersion() > maxKernel->unsigned32BitValue()) continue;
                                
                                // Retrieve Find, Replace, and Count.
                                auto find = OSDynamicCast(OSData, patch->getObject("Find"));
                                auto replace = OSDynamicCast(OSData, patch->getObject("Replace"));
                                auto count = OSDynamicCast(OSNumber, patch->getObject("Count"));

                                if (!find || !replace || !count) continue;

                                // Retrieve the binary data.
                                auto findBytes = static_cast<const uint8_t *>(find->getBytesNoCopy());
                                auto replaceBytes = static_cast<const uint8_t *>(replace->getBytesNoCopy());

                                size_t findSize = find->getLength();
                                uint32_t patchCount = count->unsigned32BitValue();

                                // Validate the patch data.
                                if (!findBytes || !replaceBytes || findSize == 0 || findSize != replace->getLength() || patchCount == 0) continue;

                                // Create and apply the lookup patch.
                                KernelPatcher::LookupPatch lookupPatch {
                                    &ADDPR(kextList)[k],
                                    findBytes,
                                    replaceBytes,
                                    findSize,
                                    patchCount
                                };

                                patcher.applyLookupPatch(&lookupPatch);
                            }
                        }
                    }
                    
                }
                DeviceInfo::deleter(deviceInfo);
            }
            
            return;
        }
    }
}
