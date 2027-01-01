//
//  kern_hdawake.cpp
//  AudioFixup
//
//  Copyright © 2026 TechProgenitor. All rights reserved.
//

#include <Headers/kern_api.hpp>
#include <Headers/kern_devinfo.hpp>
#include <Headers/kern_util.hpp>
#include "kern_hdawake.hpp"
#include <IOKit/IOService.h>

static const char *applehdaId {
    "com.apple.driver.AppleHDA"
};

static const char *applegfxhdaId {
    "com.apple.driver.AppleGFXHDA"
};

static const char *applehdacontrollerId {
    "com.apple.driver.AppleHDAController"
};

static const char *iohdafamilyId {
    "com.apple.iokit.IOHDAFamily"
};

static const char *applehdaPath[] {
    "/System/Library/Extensions/AppleHDA.kext/Contents/MacOS/AppleHDA"
};

static const char *applegfxhdaPath[] {
    "/System/Library/Extensions/AppleGFXHDA.kext/Contents/MacOS/AppleGFXHDA"
};

static const char *applehdacontrollerPath[] {
    "/System/Library/Extensions/AppleHDA.kext/Contents/PlugIns/AppleHDAController.kext/Contents/MacOS/AppleHDAController"
};

static const char *iohdafamilyPath[] {
    "/System/Library/Extensions/AppleHDA.kext/Contents/PlugIns/IOHDAFamily.kext/Contents/MacOS/IOHDAFamily"
};

static KernelPatcher::KextInfo applehdakext { applehdaId, applehdaPath, 1, {true, true}, {}, KernelPatcher::KextInfo::Unloaded };
static KernelPatcher::KextInfo applegfxhdakext { applegfxhdaId, applegfxhdaPath, 1, {true, true}, {}, KernelPatcher::KextInfo::Unloaded };
static KernelPatcher::KextInfo applehdacontrollerkext { applehdacontrollerId, applehdacontrollerPath, 1, {true, true}, {}, KernelPatcher::KextInfo::Unloaded };
static KernelPatcher::KextInfo iohdafamilykext { iohdafamilyId, iohdafamilyPath, 1, {true, true}, {}, KernelPatcher::KextInfo::Unloaded };

HDAWAKE *HDAWAKE::callbackHDAWAKE;

// Thread call used for deferred AFG power recovery.
static thread_call_t afgRecoveryCall = nullptr;

bool HDAWAKE::init() {
    callbackHDAWAKE = this;
    LiluAPI::Error error;
    
    error = lilu.onKextLoad(&iohdafamilykext, 1,
        [](void *user, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
            static_cast<HDAWAKE *>(user)->processIOHDAFamily(patcher, index, address, size);
        }, this);

    if (error != LiluAPI::Error::NoError) {
        SYSLOG("hdawake", "failed to register onPatcherLoad method %d", error);
        return false;
    }
    
    error = lilu.onKextLoad(&applehdakext, 1,
        [](void *user, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
            static_cast<HDAWAKE *>(user)->processAppleHDA(patcher, index, address, size);
        }, this);

    if (error != LiluAPI::Error::NoError) {
        SYSLOG("hdawake", "failed to register onPatcherLoad method %d", error);
        return false;
    }
    
    error = lilu.onKextLoad(&applegfxhdakext, 1,
        [](void *user, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
            static_cast<HDAWAKE *>(user)->processAppleGFXHDA(patcher, index, address, size);
        }, this);

    if (error != LiluAPI::Error::NoError) {
        SYSLOG("hdawake", "failed to register onPatcherLoad method %d", error);
        return false;
    }
    
    error = lilu.onKextLoad(&applehdacontrollerkext, 1,
        [](void *user, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
            static_cast<HDAWAKE *>(user)->processAppleHDAController(patcher, index, address, size);
        }, this);

    if (error != LiluAPI::Error::NoError) {
        SYSLOG("hdawake", "failed to register onPatcherLoad method %d", error);
        return false;
    }
    
    afgRecoveryCall = thread_call_allocate(recoverAFG, nullptr);

    return true;
}

void HDAWAKE::deinit() {
    
    // Disable pending deferred D0 threads
    if (afgRecoveryCall) {
        while (!thread_call_free(afgRecoveryCall))
            thread_call_cancel(afgRecoveryCall);

        afgRecoveryCall = nullptr;
    }
    
}

void HDAWAKE::executeAudioEvent(AppleHDADriver *that, OSArray *currentEvent) {
    
    // Iterate event dictionaries
    // Read Command and Delay
    // Decode HDA verb
    // Execute verb
    
    if (currentEvent) {
        
        // Iterate through all verb commands assigned to the audio event.
        for (unsigned int i = 0; i < currentEvent->getCount(); i++) {
            
            // Retrieve pointer to the current verb command.
            auto event = OSDynamicCast(OSDictionary, currentEvent->getObject(i));
            if (event) {
                
                // Retrieve Command and Delay Information
                auto command = OSDynamicCast(OSData, event->getObject("Command"));
                auto delay = OSDynamicCast(OSNumber, event->getObject("Delay"));
                
                // Run the delay in milliseconds.
                if (delay) {
                    auto delayMs = delay->unsigned32BitValue();
                    delayMs = min(delayMs, 1000U);
                    IODelay(delayMs * 1000);
                }
                
                // Execute the verb command.
                if (command && command->getLength() == 4) {
                    
                    // Retrieve the raw command data as an array of individual bytes.
                    const auto bytes = static_cast<const uint8_t *>(command->getBytesNoCopy());
                    
                    // Combine the four command bytes into a single 32-bit HDA command (big-endian).
                    // Cast to 32-bit to accommodate bit shifting.
                    // HDA command format:
                    // | Reserved (5 bits) | NID (7 bits) | Verb (12 bits) | Parameter (8 bits) |
                    if (bytes) {
                        uint32_t verbCommand =
                        (static_cast<uint32_t>(bytes[0]) << 24) |
                        (static_cast<uint32_t>(bytes[1]) << 16) |
                        (static_cast<uint32_t>(bytes[2]) << 8) |
                        static_cast<uint32_t>(bytes[3]);
                        
                        // Extract command data into args for the execute verb function.
                        uint16_t nid = (verbCommand >> 20) & 0x7F;
                        uint16_t verb = (verbCommand >> 8) & 0xFFF;
                        uint16_t param = verbCommand & 0xFF;
                        
                        // Check that the execute verb function pointer and AppleHDADriver pointer are active.
                        if (callbackHDAWAKE->orgExecuteVerb && that) {
                            
                            // Cast the AppleHDADriver pointer into an IORegistry pointer.
                            IORegistryEntry *IOHDACodecDevice = reinterpret_cast<IORegistryEntry *>(that);
                            
                            // Walk up the IORegistry hierarchy to retrieve the IOHDACodecDevice pointer.
                            for (int i = 0; i < 4; i++) {
                                
                                // Defensive check for null to prevent a kernel panic.
                                if (!IOHDACodecDevice)
                                    break;
                                
                                // Retrieve the next parent IORegistry pointer.
                                IOHDACodecDevice = IOHDACodecDevice->getParentEntry(gIOServicePlane);
                            }
                            
                            // Defensive check to ensure the above for loop completed successfully.
                            if (IOHDACodecDevice) {
                                
                                // Retrieve the vendor ID device property of IOHDACodecDevice
                                // to ensure that we acquired the correct IORegistry pointer.
                                auto vendorID = OSDynamicCast(OSNumber, IOHDACodecDevice->getProperty("IOHDACodecVendorID"));
                                
                                // Check that the vendor ID property was retrieved successfully.
                                if (vendorID) {
                                    uint16_t codecVendor = vendorID->unsigned32BitValue() >> 16;
                                    
                                    // Block events from GPU audio codecs.
                                    if (codecVendor != 0x8086 &&  // Intel
                                        codecVendor != 0x1002 &&  // AMD
                                        codecVendor != 0x10DE) {  // NVIDIA
                                        
                                        // Execute the verb command.
                                        unsigned int output = 0;
                                        callbackHDAWAKE->orgExecuteVerb(IOHDACodecDevice, nid, verb, param, &output, true);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

IOReturn HDAWAKE::wrapProtectedPowerChangeAction(AppleHDADriver *that, uint32_t powerState) {
    IOReturn ret = FunctionCast(wrapProtectedPowerChangeAction, callbackHDAWAKE->orgProtectedPowerChangeAction)(that, powerState);
    
    IORegistryEntry *AppleHDACodecGeneric = reinterpret_cast<IORegistryEntry *>(that);
    AppleHDACodecGeneric = AppleHDACodecGeneric->getParentEntry(gIOServicePlane);

    if (AppleHDACodecGeneric) {
        
        auto sleepStatus = OSDynamicCast(OSBoolean, AppleHDACodecGeneric->getProperty("af-sleep-status"));
        bool sleeping = sleepStatus && sleepStatus->getValue();

        if (powerState == AudioDeviceSleep) {
            AppleHDACodecGeneric->setProperty("af-sleep-status", kOSBooleanTrue);
        } else if (sleeping && (powerState == AudioDeviceIdle || powerState == AudioDeviceActive)) {
            // Dispatch configured wake verbs.
            AppleHDACodecGeneric->setProperty("af-sleep-status", kOSBooleanFalse);
            
            // Retrieve the HDEF IORegistry pointer.
            auto deviceInfo = DeviceInfo::create();
            if (deviceInfo) {
                auto hdef = deviceInfo->audioBuiltinAnalog;
                if (hdef) {
                    
                    // Retrieve the IOAudioEvents property.
                    auto audioEvents = OSDynamicCast(OSDictionary, hdef->getProperty("IOAudioEvents"));
                    
                    // Check if the IOAudioEvents property was retrieved.
                    if (audioEvents) {
                        DBGLOG("afg", "IOAudioEvents found on HDEF");
                        
                        // Retrieve the Devices property.
                        auto system = OSDynamicCast(OSDictionary, audioEvents->getObject("System"));
                        
                        // Check if the System property was retrieved.
                        if (system) {
                            DBGLOG("afg", "System event configuration found");
                            
                            // Retrieve the event type.
                            auto wakeEvent = OSDynamicCast(OSArray, system->getObject("Wake"));
                            executeAudioEvent(that, wakeEvent);
                        }
                    }
                }
                
                DeviceInfo::deleter(deviceInfo);
            }
        }
    }

    return ret;
}

int HDAWAKE::wrapPerformFormatChange(AppleHDAEngineOutput *that, IOAudioStream *stream, const IOAudioStreamFormat *format, const IOAudioSampleRate *samplerate) {
    int ret = FunctionCast(wrapPerformFormatChange, callbackHDAWAKE->orgPerformFormatChange)(that, stream, format, samplerate);
    
    uint32_t AFGLowPowerState = 0;
    bool retrievedAFGLowPowerState = false;
    
    // check if afg-force is enabled
    if (callbackHDAWAKE->afgForceEnabled && callbackHDAWAKE->orgExecuteVerb && that) {
        auto deviceInfo = DeviceInfo::create();
        if (deviceInfo) {
            
            // get the HDEF IORegistry pointer
            auto hdef = deviceInfo->audioBuiltinAnalog;
            if (hdef) {
                
                // check if the AFGLowPowerState device property exists
                if (WIOKit::getOSDataValue(hdef, "AFGLowPowerState", AFGLowPowerState)) {
                    retrievedAFGLowPowerState = true;
                    DBGLOG("afg", "AFG low-power state: %u", AFGLowPowerState);
                }
            }
            
            // cleanup HDEF pointer
            DeviceInfo::deleter(deviceInfo);
        }
        
        if (retrievedAFGLowPowerState) {
            
            // Walk up the IORegistry to the IOHDACodecDevice pointer
            IOService *service = OSDynamicCast(IOService, (OSObject *)that);
            
            for (int i = 0; service && i < 5; i++) {
                service = service->getProvider();
            }
            
            IORegistryEntry *IOHDACodecDevice = service;
            
            // Defensive check to ensure the above for loop completed successfully.
            if (IOHDACodecDevice) {
                
                // Retrieve the vendor ID device property of IOHDACodecDevice
                // to ensure that we acquired the correct IORegistry pointer.
                auto vendorID = OSDynamicCast(OSNumber, IOHDACodecDevice->getProperty("IOHDACodecVendorID"));
                
                // Check that the vendor ID property was retrieved successfully.
                if (vendorID) {
                    uint16_t codecVendor = vendorID->unsigned32BitValue() >> 16;
                    
                    // Block events from GPU audio codecs.
                    if (codecVendor != 0x8086 &&  // Intel
                        codecVendor != 0x1002 &&  // AMD
                        codecVendor != 0x10DE) {  // NVIDIA
                        
                        // Execute the verb command.
                        unsigned int output = 0;
                        callbackHDAWAKE->orgExecuteVerb(IOHDACodecDevice, 0x1, 0x705, 0x3, &output, true);
                        // If afg-recovery isn't enabled send a D0 verb command to the codec
                        if (!callbackHDAWAKE->afgRecoveryEnabled) {
                            if (callbackHDAWAKE->d0EntryDelay > 0)
                                IODelay(callbackHDAWAKE->d0EntryDelay * 1000);
                            unsigned int output = 0;
                            callbackHDAWAKE->orgExecuteVerb(IOHDACodecDevice, 0x1, 0x705, 0x0, &output, true);
                        }
                    }
                }
            }
        }
    }
    return ret;
}

int HDAWAKE::wrapSetPowerState(AppleHDANode *that, uint powerState, bool force) {
    
    // Retrieve current Node ID being processed
    uint8_t currentNodeBeingProcessed = 0;
    bool retrievedCurrentNodeID = callbackHDAWAKE->orgNodeID != nullptr;
    if (retrievedCurrentNodeID)
        currentNodeBeingProcessed = callbackHDAWAKE->orgNodeID(that);
    
    // Check that current codec only has analog I/O.
    bool isAnalogCodec = false;
    bool retrievedCurrentVendorProductID = callbackHDAWAKE->orgVendorProductID != nullptr;
    if (retrievedCurrentVendorProductID) {
        uint16_t currentVendorID = callbackHDAWAKE->orgVendorProductID(that) >> 16;
        isAnalogCodec = currentVendorID != 0x8086 &&  // Intel
                        currentVendorID != 0x1002 &&  // AMD
                        currentVendorID != 0x10DE;    // NVIDIA
    }
    
    // Delay entry into D0 for the selected AFG node.
    if (powerState == 0 && retrievedCurrentNodeID &&
        currentNodeBeingProcessed == callbackHDAWAKE->selectedNodeForRecovery &&
        isAnalogCodec && callbackHDAWAKE->d0EntryDelay > 0) {
            IODelay(callbackHDAWAKE->d0EntryDelay * 1000);
    }
            
    int ret = FunctionCast(wrapSetPowerState, callbackHDAWAKE->orgSetPowerState)(that, powerState, force);
    
    // Schedule deferred AFG recovery when the selected node exits D0.
    if (powerState > 0 && retrievedCurrentNodeID &&
        currentNodeBeingProcessed == callbackHDAWAKE->selectedNodeForRecovery &&
        isAnalogCodec && callbackHDAWAKE->afgRecoveryEnabled) {
        // Queue deferred AFG D0 recovery.
        if (afgRecoveryCall != nullptr)
            thread_call_enter1(afgRecoveryCall, reinterpret_cast<thread_call_param_t>(that));
    }
        
    return ret;
}

void HDAWAKE::recoverAFG(thread_call_param_t param0, thread_call_param_t param1) {

    AppleHDANode *that = reinterpret_cast<AppleHDANode *>(param1);
    
    if (that == nullptr)
        return;
    
    callbackHDAWAKE->wrapSetPowerState(that, 0, true);
}

void HDAWAKE::loadConfiguration(DeviceInfo *deviceInfo) {
    
    if (deviceInfo) {
        
        // Retrieve HDEF device properties for AFG configuration.
        auto hdef = deviceInfo->audioBuiltinAnalog;
        
        if (hdef) {
            
            OSData *afgRecoveryEnabledValue = OSDynamicCast(OSData, hdef->getProperty("afg-recovery"));
            if (afgRecoveryEnabledValue && afgRecoveryEnabledValue->getLength() > 0 &&
                static_cast<const uint8_t *>(afgRecoveryEnabledValue->getBytesNoCopy())[0] != 0) {
                callbackHDAWAKE->afgRecoveryEnabled = true;
            }
            
            OSData *afgForceEnabledValue = OSDynamicCast(OSData, hdef->getProperty("afg-force"));
            if (afgForceEnabledValue && afgForceEnabledValue->getLength() > 0 &&
                static_cast<const uint8_t *>(afgForceEnabledValue->getBytesNoCopy())[0] != 0) {
                callbackHDAWAKE->afgForceEnabled = true;
            }
            
            if (WIOKit::getOSDataValue(hdef, "afg-node", callbackHDAWAKE->selectedNodeForRecovery)) {
                DBGLOG("afg", "selected node: %u", callbackHDAWAKE->selectedNodeForRecovery);
            }
            
            if (WIOKit::getOSDataValue(hdef, "afg-delay", callbackHDAWAKE->d0EntryDelay)) {
                DBGLOG("afgondelay", "found afg-delay override %u ms", callbackHDAWAKE->d0EntryDelay);
                
                // Delay cannot be longer than one second.
                if (callbackHDAWAKE->d0EntryDelay > 1000)
                    callbackHDAWAKE->d0EntryDelay = 1000;
            }
            
        } else {
            SYSLOG("afg", "analog controller not found");
        }
        
        DeviceInfo::deleter(deviceInfo);
    }
}

void HDAWAKE::wrapLogTags(AppleHDADriver *that, uint statelessTag, uint statefulTag) {
    DBGLOG("hdawake", "logTags called: param1=0x%X param2=0x%X", statelessTag, statefulTag);
    FunctionCast(wrapLogTags, callbackHDAWAKE->orgLogTags)(that, statelessTag, statefulTag);
    
    // Retrieve the HDEF IORegistry pointer.
    auto deviceInfo = DeviceInfo::create();
    if (deviceInfo) {
        auto hdef = deviceInfo->audioBuiltinAnalog;
        if (hdef) {
            
            // Retrieve the IOAudioEvents property.
            auto audioEvents = OSDynamicCast(OSDictionary, hdef->getProperty("IOAudioEvents"));
                
                // Check if the IOAudioEvents property was retrieved.
                if (audioEvents) {
                    DBGLOG("afg", "IOAudioEvents found on HDEF");
                    
                    // Retrieve the Devices property.
                    auto devices = OSDynamicCast(OSDictionary, audioEvents->getObject("Devices"));
                    
                    // Check if the Devices property was retrieved.
                    if (devices) {
                        DBGLOG("afg", "Device event configuration found");
                        
                        // Retrieve the Device type.
                        const char *statelessTagName = nullptr;
                        switch (statelessTag) {
                            case 0x01: statelessTagName = "LineOut"; break;
                            case 0x02: statelessTagName = "Speaker"; break;
                            case 0x03: statelessTagName = "Headphone"; break;
                            case 0x04: statelessTagName = "SPDIFOut"; break;
                            case 0x05: statelessTagName = "LineIn"; break;
                            case 0x06: statelessTagName = "MicIn"; break;
                            case 0x07: statelessTagName = "SPDIFIn"; break;
                            case 0x08: statelessTagName = "Headphone2"; break;
                            case 0x09: statelessTagName = "ExternalMic"; break;
                            case 0x0A: statelessTagName = "ExternalMic2"; break;
                        }
                        
                        // Retrieve the Device event.
                        const char *statefulTagName = nullptr;
                        switch (statefulTag % 2) {
                            case 0x00: statefulTagName = "Extracted"; break;
                            case 0x01: statefulTagName = "Inserted"; break;
                        }
                        
                        // Check if a supported device/event was detected.
                        if (statelessTagName && statefulTagName) {
                        
                            // Retrieve the device type.
                            auto deviceType = OSDynamicCast(OSDictionary, devices->getObject(statelessTagName));
                            if (deviceType) {
                                
                                // Retrieve the event type.
                                auto deviceEvent = OSDynamicCast(OSArray, deviceType->getObject(statefulTagName));
                                executeAudioEvent(that, deviceEvent);
                            }
                        }
                    }
   
                } else {
                    DBGLOG("afg", "IOAudioEvents not found on HDEF");
                }
            
        } else {
            SYSLOG("afg", "analog controller not found");
        }
        
        // Clean up the HDEF IORegistry pointer.
        DeviceInfo::deleter(deviceInfo);
    }
    
}

int HDAWAKE::wrapStartAction(AppleHDADriver *that) {
    // Retrieve information about the built-in audio controller.
    auto deviceInfo = DeviceInfo::create();

    if (deviceInfo) {
        auto hdef = deviceInfo->audioBuiltinAnalog;
        
        if (hdef) {
            OSObject *layoutObject = hdef->copyProperty("Layout");
            OSObject *platformObject = hdef->copyProperty("Platform");
            auto layout = OSDynamicCast(OSDictionary, layoutObject);
            auto platform = OSDynamicCast(OSDictionary, platformObject);

            if (layout && platform && that) {
                // Retrieve the pointer used to retrieve
                // the layoutID file.
                auto base = reinterpret_cast<uint8_t *>(that);
                auto layoutID = reinterpret_cast<uint32_t *>(base + 0x110);
                
                // Save the original layout ID for restoration in wrapCompleteStart().
                callbackHDAWAKE->orgLayoutID = *layoutID;
                
                // Substitute layoutID 7 to trick macOS into loading
                // an existing file that we'll eventually overwrite.
                *layoutID = 7;
                callbackHDAWAKE->layoutIDSubstituted = true;
            }
            
            if (layoutObject)
                layoutObject->release();

            if (platformObject)
                platformObject->release();
        }
        
        DeviceInfo::deleter(deviceInfo);
    }
    
    return FunctionCast(wrapStartAction, callbackHDAWAKE->orgStartAction)(that);
}

uint HDAWAKE::wrapCompleteStart(AppleHDADriver *that) {
    // Restore the original layout ID before AppleHDA publishes it.
    if (that && callbackHDAWAKE->layoutIDSubstituted) {
        auto base = reinterpret_cast<uint8_t *>(that);
        auto layoutID = reinterpret_cast<uint32_t *>(base + 0x110);

        *layoutID = callbackHDAWAKE->orgLayoutID;
        callbackHDAWAKE->layoutIDSubstituted = false;
    }
    
    // Retrieve information about the built-in audio controller.
    auto deviceInfo = DeviceInfo::create();

    if (deviceInfo) {
        auto hdef = deviceInfo->audioBuiltinAnalog;

        if (hdef) {
            // Retrieve Layout and Platform dictionaries from HDEF.
            // copyProperty() returns an owned reference to the existing object;
            // it does not duplicate the dictionary itself.
            OSObject *layoutObject = hdef->copyProperty("Layout");
            OSObject *platformObject = hdef->copyProperty("Platform");
            
            // Verify that both properties contain OSDictionary objects.
            auto layout = OSDynamicCast(OSDictionary, layoutObject);
            auto platform = OSDynamicCast(OSDictionary, platformObject);

            if (layout && platform && that) {
                // Treat the AppleHDADriver instance as raw byte-addressable memory.
                auto base = reinterpret_cast<uint8_t *>(that);
                
                // Locate AppleHDA's internal Layout and Platform dictionary pointer slots.
                // These offsets were identified by reverse-engineering AppleHDADriver's
                // Layout and Platform loading handlers and completeStart().
                auto layoutSlot = reinterpret_cast<OSDictionary **>(base + 0xE8);
                auto platformSlot = reinterpret_cast<OSDictionary **>(base + 0xF0);
                
                // Save the original dictionary pointers before replacing them.
                auto oldLayout = *layoutSlot;
                auto oldPlatform = *platformSlot;
                
                // Replace AppleHDA's dictionary pointers with the dictionaries retrieved from HDEF.
                // Transfer ownership of the references acquired by copyProperty() to AppleHDA.
                // AppleHDA will release these references during completeStart() cleanup.
                *layoutSlot = layout;
                *platformSlot = platform;
                
                // Release the original dictionaries that AppleHDA previously owned.
                if (oldLayout) {
                    oldLayout->release();
                }

                if (oldPlatform) {
                    oldPlatform->release();
                }

                DBGLOG("hdawake", "replaced AppleHDA Layout and Platform dictionaries");
            } else {
                // Replacement failed, so we must release the references acquired
                // by copyProperty() because ownership was never transferred.
                if (layoutObject) {
                    layoutObject->release();
                }

                if (platformObject) {
                    platformObject->release();
                }

                SYSLOG("hdawake", "failed to retrieve Layout or Platform dictionaries");
            }
        } else {
            SYSLOG("hdawake", "analog controller not found");
        }
        
        // Clean up the DeviceInfo instance.
        DeviceInfo::deleter(deviceInfo);
    }
    
    // Continue execution using Apple's original completeStart() implementation.
    return FunctionCast(wrapCompleteStart, callbackHDAWAKE->orgCompleteStart)(that);
}

const OSNumber* HDAWAKE::retrieveSpoofedGFXHDACodecID(IORegistryEntry* HDAU) {
    
    // Walk up the IORegistry hierarchy to retrieve the HDAU pointer.
    for (int i = 0; i < 2; i++) {

        // Defensive check for null to prevent a kernel panic.
        if (!HDAU)
            break;
            
        // Retrieve the next parent IORegistry pointer.
        HDAU = HDAU->getParentEntry(gIOServicePlane);
    }
        
    if (HDAU)
        return OSDynamicCast(OSNumber, HDAU->getProperty("IOHDACodecSpoofedID"));
    
    return nullptr;
}

const OSNumber* HDAWAKE::retrieveSpoofedHDACodecID(IORegistryEntry* IOHDACodecDevice) {
    
    // Walk up the IORegistry hierarchy to retrieve the IOHDACodecDevice pointer.
    for (int i = 0; i < 3; i++) {

        // Defensive check for null to prevent a kernel panic.
        if (!IOHDACodecDevice)
            break;
            
        // Retrieve the next parent IORegistry pointer.
        IOHDACodecDevice = IOHDACodecDevice->getParentEntry(gIOServicePlane);
    }
        
    if (IOHDACodecDevice)
        return OSDynamicCast(OSNumber, IOHDACodecDevice->getProperty("IOHDACodecSpoofedID"));
    
    return nullptr;
}

void* HDAWAKE::wrapCreateAppleGFXHDAWidget(void* codecID) {
    if (codecID) {
        // Retrieve the owning AppleGFXHDADriver instance.
        IORegistryEntry* AppleGFXHDADriver = *reinterpret_cast<IORegistryEntry**>(reinterpret_cast<uint8_t*>(codecID) - 0xB8);
        if (AppleGFXHDADriver) {
            const OSNumber *spoofedCodecID = retrieveSpoofedGFXHDACodecID(AppleGFXHDADriver);
            if (spoofedCodecID) {
                uint32_t* currentCodecID = reinterpret_cast<uint32_t*>(codecID);
                uint32_t originalCodecID = *currentCodecID;
                *currentCodecID = spoofedCodecID->unsigned32BitValue();
                auto* widget = FunctionCast(wrapCreateAppleGFXHDAWidget, callbackHDAWAKE->orgCreateAppleGFXHDAWidget)(codecID);
                *currentCodecID = originalCodecID;
                return widget;
            }
        }
    }
    return FunctionCast(wrapCreateAppleGFXHDAWidget, callbackHDAWAKE->orgCreateAppleGFXHDAWidget)(codecID);
}

void* HDAWAKE::wrapCreateAppleHDAWidget(void* codecID) {
    if (codecID) {
        // Retrieve the owning AppleHDACodecGeneric instance.
        IORegistryEntry* AppleHDACodecGeneric = *reinterpret_cast<IORegistryEntry**>(reinterpret_cast<uint8_t*>(codecID) - 0xC8);
        if (AppleHDACodecGeneric) {
            const OSNumber *spoofedCodecID = retrieveSpoofedHDACodecID(AppleHDACodecGeneric);
            if (spoofedCodecID) {
                uint32_t* currentCodecID = reinterpret_cast<uint32_t*>(codecID);
                uint32_t originalCodecID = *currentCodecID;
                *currentCodecID = spoofedCodecID->unsigned32BitValue();
                auto* widget = FunctionCast(wrapCreateAppleHDAWidget, callbackHDAWAKE->orgCreateAppleHDAWidget)(codecID);
                *currentCodecID = originalCodecID;
                return widget;
            }
        }
    }
    return FunctionCast(wrapCreateAppleHDAWidget, callbackHDAWAKE->orgCreateAppleHDAWidget)(codecID);
}

void* HDAWAKE::wrapCreateAppleGFXHDAFunctionGroup(void* codecID) {
    if (codecID) {
        // Retrieve the owning AppleGFXHDADriver instance.
        IORegistryEntry* AppleGFXHDADriver = reinterpret_cast<IORegistryEntry*>(reinterpret_cast<uint8_t*>(codecID) - 0x22C);
        if (AppleGFXHDADriver) {
            const OSNumber *spoofedCodecID = retrieveSpoofedGFXHDACodecID(AppleGFXHDADriver);
            if (spoofedCodecID) {
                uint32_t* currentCodecID = reinterpret_cast<uint32_t*>(codecID);
                uint32_t originalCodecID = *currentCodecID;
                *currentCodecID = spoofedCodecID->unsigned32BitValue();
                auto* functiongroup = FunctionCast(wrapCreateAppleGFXHDAFunctionGroup, callbackHDAWAKE->orgCreateAppleGFXHDAFunctionGroup)(codecID);
                *currentCodecID = originalCodecID;
                return functiongroup;
            }
        }
    }
    return FunctionCast(wrapCreateAppleGFXHDAFunctionGroup, callbackHDAWAKE->orgCreateAppleGFXHDAFunctionGroup)(codecID);
}

void* HDAWAKE::wrapCreateAppleHDAFunctionGroup(void* codecID) {
    if (codecID) {
        // Retrieve the owning AppleHDACodecGeneric instance.
        IORegistryEntry* AppleHDACodecGeneric = reinterpret_cast<IORegistryEntry*>(reinterpret_cast<uint8_t*>(codecID) - 0xE4);
        if (AppleHDACodecGeneric) {
            const OSNumber *spoofedCodecID = retrieveSpoofedHDACodecID(AppleHDACodecGeneric);
            if (spoofedCodecID) {
                uint32_t* currentCodecID = reinterpret_cast<uint32_t*>(codecID);
                uint32_t originalCodecID = *currentCodecID;
                *currentCodecID = spoofedCodecID->unsigned32BitValue();
                auto* functiongroup = FunctionCast(wrapCreateAppleHDAFunctionGroup, callbackHDAWAKE->orgCreateAppleHDAFunctionGroup)(codecID);
                *currentCodecID = originalCodecID;
                return functiongroup;
            }
        }
    }
    return FunctionCast(wrapCreateAppleHDAFunctionGroup, callbackHDAWAKE->orgCreateAppleHDAFunctionGroup)(codecID);
}

void HDAWAKE::processIOHDAFamily(KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
    if (progressIOHDAFamilyState != ProcessingIOHDAFamilyState::EverythingDone) {
        if (iohdafamilykext.loadIndex == index) {
            DBGLOG("hdawake", "found %s", iohdafamilykext.id);
            
            orgExecuteVerb = reinterpret_cast<t_ExecuteVerb>(patcher.solveSymbol(index, "__ZN16IOHDACodecDevice11executeVerbEtttPjb"));
            
            if (patcher.getError() == KernelPatcher::Error::NoError) {
                DBGLOG("hdawake", "executeVerb symbol resolved");
                progressIOHDAFamilyState |= ProcessingIOHDAFamilyState::HDAPatched;
            } else {
                SYSLOG("hdawake", "failed to resolve executeVerb symbol");
                patcher.clearError();
                return;
            }
            
        }
    }
}

void HDAWAKE::processAppleHDAController(KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
    if (progressAppleHDAControllerState != ProcessingAppleHDAControllerState::EverythingDone) {
        if (applehdacontrollerkext.loadIndex == index) {
            DBGLOG("hdawake", "found %s", applehdacontrollerkext.id);
            
            // Retrieve information about the built-in audio controller.
            auto deviceInfo = DeviceInfo::create();
            
            if (deviceInfo) {
                
                // Retrieve HDEF device properties for AFG configuration.
                auto hdef = deviceInfo->audioBuiltinAnalog;
                
                if (hdef) {
                    OSNumber *spoofedControllerID = OSDynamicCast(OSNumber, hdef->getProperty("IOHDAControllerSpoofedID"));
                    if (spoofedControllerID) {
                        uint32_t spoofedID = spoofedControllerID->unsigned32BitValue();
                        
                        // Patch Vendor ID
                        uint8_t VID[2] {static_cast<uint8_t>(spoofedID >> 24), static_cast<uint8_t>(spoofedID >> 16)};
                        uint8_t findVID[] {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x00, 0x00, 0xBE, 0x02, 0x00, 0x00, 0x00, 0x48, 0x89, 0xDF};
                        uint8_t findVIDMask[] {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
                        uint8_t replVID[] {0xB8, VID[1], VID[0], 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
                        uint8_t replVIDMask[] {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
                        
                        bool VendorIDPatched = KernelPatcher::findAndReplaceWithMask(
                            reinterpret_cast<void *>(address), size,
                            findVID, sizeof(findVID),
                            findVIDMask, sizeof(findVIDMask),
                            replVID, sizeof(replVID),
                            replVIDMask, sizeof(replVIDMask),
                            1, 0
                        );
                        
                        if (VendorIDPatched)
                            DBGLOG("hdawake", "AppleHDAController Vendor ID Patched");
                        else
                            SYSLOG("hdawake", "Failed To Patch AppleHDAController Vendor ID");
                        
                        // Patch Device ID
                        uint8_t DID[2] {static_cast<uint8_t>(spoofedID >> 8), static_cast<uint8_t>(spoofedID)};
                        uint8_t findDID[] {0x0E, 0x00, 0x00, 0xBE, 0x02, 0x00, 0x00, 0x00, 0x48, 0x89, 0xDF, 0x00, 0x00, 0x00, 0x00, 0x00};
                        uint8_t findDIDMask[] {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00};
                        uint8_t replDID[] {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xB8, DID[1], DID[0], 0x00, 0x00};
                        uint8_t replDIDMask[] {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
                        
                        bool DeviceIDPatched = KernelPatcher::findAndReplaceWithMask(
                            reinterpret_cast<void *>(address), size,
                            findDID, sizeof(findDID),
                            findDIDMask, sizeof(findDIDMask),
                            replDID, sizeof(replDID),
                            replDIDMask, sizeof(replDIDMask),
                            1, 0
                        );
                        
                        if (DeviceIDPatched)
                            DBGLOG("hdawake", "AppleHDAController Device ID Patched");
                        else
                            SYSLOG("hdawake", "Failed To Patch AppleHDAController Device ID");
                        
                    } else {
                        DBGLOG("hdawake", "No Controller ID Spoofing Configured");
                    }
                }
                // Clean up the DeviceInfo instance.
                DeviceInfo::deleter(deviceInfo);
            }
            progressAppleHDAControllerState |= ProcessingAppleHDAControllerState::HDAPatched;
        }
    }
}

void HDAWAKE::processAppleGFXHDA(KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
    if (progressAppleGFXHDAState != ProcessingAppleGFXHDAState::EverythingDone) {
        if (applegfxhdakext.loadIndex == index) {
            DBGLOG("hdawake", "found %s", applegfxhdakext.id);
            
            KernelPatcher::RouteRequest requests[] {
                KernelPatcher::RouteRequest("__ZN31AppleGFXHDAFunctionGroupFactory27createAppleHDAFunctionGroupEP11DevIdStruct", wrapCreateAppleGFXHDAFunctionGroup, orgCreateAppleGFXHDAFunctionGroup),
                KernelPatcher::RouteRequest("__ZN24AppleGFXHDAWidgetFactory20createAppleHDAWidgetEP11DevIdStruct", wrapCreateAppleGFXHDAWidget, orgCreateAppleGFXHDAWidget)
            };
            patcher.routeMultiple(index, requests, address, size);
            
            if (patcher.getError() == KernelPatcher::Error::NoError) {
                DBGLOG("hdawake", "AppleGFXHDA hooks installed");
                progressAppleGFXHDAState |= ProcessingAppleGFXHDAState::HDAPatched;
            } else {
                SYSLOG("hdawake", "failed to hook AppleGFXHDA");
                patcher.clearError();
                return;
            }
        }
    }
}


void HDAWAKE::processAppleHDA(KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
    if (progressAppleHDAState != ProcessingAppleHDAState::EverythingDone) {
        if (applehdakext.loadIndex == index) {
            DBGLOG("hdawake", "found %s", applehdakext.id);
            
            orgNodeID = reinterpret_cast<t_NodeID>(patcher.solveSymbol(index, "__ZN12AppleHDANode6nodeIDEv"));
            orgVendorProductID = reinterpret_cast<t_VendorProductID>(patcher.solveSymbol(index, "__ZN12AppleHDANode15vendorProductIDEv"));
            
            loadConfiguration(DeviceInfo::create());
            
            KernelPatcher::RouteRequest requests[] {
                KernelPatcher::RouteRequest("__ZN12AppleHDANode13setPowerStateEjb", wrapSetPowerState, orgSetPowerState),
                KernelPatcher::RouteRequest(symPerformFormatChange, wrapPerformFormatChange, orgPerformFormatChange),
                KernelPatcher::RouteRequest("__ZN14AppleHDADriver7logTagsEjj", wrapLogTags, orgLogTags),
                KernelPatcher::RouteRequest("__ZN14AppleHDADriver11startActionEv", wrapStartAction, orgStartAction),
                KernelPatcher::RouteRequest("__ZN14AppleHDADriver13completeStartEv", wrapCompleteStart, orgCompleteStart),
                KernelPatcher::RouteRequest("__ZN14AppleHDADriver26protectedPowerChangeActionE24_IOAudioDevicePowerState", wrapProtectedPowerChangeAction, orgProtectedPowerChangeAction),
                KernelPatcher::RouteRequest("__ZN28AppleHDAFunctionGroupFactory27createAppleHDAFunctionGroupEP11DevIdStruct", wrapCreateAppleHDAFunctionGroup, orgCreateAppleHDAFunctionGroup),
                KernelPatcher::RouteRequest("__ZN21AppleHDAWidgetFactory20createAppleHDAWidgetEP11DevIdStruct", wrapCreateAppleHDAWidget, orgCreateAppleHDAWidget)
            };
            patcher.routeMultiple(index, requests, address, size);
            
            if (patcher.getError() == KernelPatcher::Error::NoError) {
                DBGLOG("hdawake", "AppleHDA hooks installed");
                progressAppleHDAState |= ProcessingAppleHDAState::HDAPatched;
            } else {
                SYSLOG("hdawake", "failed to hook AppleHDA");
                patcher.clearError();
                return;
            }
        }
    }
}
