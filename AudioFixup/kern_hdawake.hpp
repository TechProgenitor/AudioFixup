//
//  kern_hdawake.hpp
//  AudioFixup
//
//  Copyright © 2026 TechProgenitor. All rights reserved.
//

#ifndef kern_hdawake_hpp
#define kern_hdawake_hpp

#include <Headers/kern_patcher.hpp>
#include <IOKit/IOService.h>
#include <IOKit/audio/IOAudioStream.h>

class AppleHDAEngineOutput;
class AppleHDADriver;
class AppleHDANode;
class DeviceInfo;

class HDAWAKE {
public:
    bool init();
    void deinit();

private:
    /**
     *  Private self instance for callbacks
     */
    static HDAWAKE *callbackHDAWAKE;
    
    /**
     * Patch kext if needed and prepare other patches
     *
     * @param patcher KernelPatcher instance
     * @param index   kinfo handle
     * @param address kinfo load address
     * @param size    kinfo memory size
     */
    void processAppleHDA(KernelPatcher &patcher, size_t index,
                     mach_vm_address_t address, size_t size);
    
    void processAppleGFXHDA(KernelPatcher &patcher, size_t index,
                     mach_vm_address_t address, size_t size);
    
    void processAppleHDAController(KernelPatcher &patcher, size_t index,
                     mach_vm_address_t address, size_t size);
    
    void processIOHDAFamily(KernelPatcher &patcher, size_t index,
                     mach_vm_address_t address, size_t size);
    
    void loadConfiguration(DeviceInfo *deviceInfo);
    bool afgRecoveryEnabled = false;
    bool afgForceEnabled = false;
    uint8_t selectedNodeForRecovery = 1;
    uint32_t d0EntryDelay = 0;
    
    static void executeAudioEvent(AppleHDADriver *that, OSArray *currentEvent);

    /**
     * setPowerState wrapper
     */
    static int wrapSetPowerState(AppleHDANode *that, uint powerState, bool force);
    
    /**
     * Original setPowerState
     */
    mach_vm_address_t orgSetPowerState {};
    
    /**
     *  Prototype of orgNodeID
     */
    using t_NodeID = uint8_t (*)(AppleHDANode *);
    
    /**
     *  Original nodeID function
     */
    t_NodeID orgNodeID {};
    
    /**
     *  Prototype of orgVendorProductID
     */
    using t_VendorProductID = uint64_t (*)(AppleHDANode *);
    
    /**
     *  Original vendorProductID function
     */
    t_VendorProductID orgVendorProductID {};

    /**
     * Concurrent Thread for Deferring D0
     */
    static void recoverAFG(thread_call_param_t param0, thread_call_param_t param1);
    
    /**
     * AppleHDADriver::protectedPowerChangeAction original method
     */
    static IOReturn wrapProtectedPowerChangeAction(AppleHDADriver *that, uint32_t powerState);
    
    /**
     *  @enum IOAudioDevicePowerState
     *  @abstract Identifies the power state of the audio device
     *  @discussion A newly created IOAudioDevices defaults to the idle state.
     *  @constant kIOAudioDeviceSleep State set when the system is going to sleep
     *  @constant kIOAudioDeviceIdle State when the system is awake but none of the IOAudioEngines are in use
     *  @constant kIOAudioDeviceActive State when one ore more IOAudioEngines are in use.  This state transition must complete before the system will begin playing audio.
     */
    enum ALCAudioDevicePowerState {
        AudioDeviceSleep  = 0, // When sleeping
        AudioDeviceIdle   = 1, // When no audio engines running
        AudioDeviceActive = 2  // audio engines running
    };

    /**
     * Original protectedPowerChangeAction function
     */
    mach_vm_address_t orgProtectedPowerChangeAction {0};
    
    /**
     *  performFormatChange method symbol
     */
    static constexpr const char *symPerformFormatChange = "__ZN20AppleHDAEngineOutput19performFormatChangeEP13IOAudioStreamPK20_IOAudioStreamFormatPK18_IOAudioSampleRate";
    
    /**
     *  Hooked performFormatChange method triggering a verb sequence on jack event
     */
    static int wrapPerformFormatChange(AppleHDAEngineOutput *that, IOAudioStream *stream, const IOAudioStreamFormat *format, const IOAudioSampleRate *samplerate);
    
    /**
     *  AppleHDAEngineOutput::performFormatChange original method
     */
    mach_vm_address_t orgPerformFormatChange {0};
    
    /**
     *  Hooked logTags method
     */
    static void wrapLogTags(AppleHDADriver *that, uint param1, uint param2);
    
    /**
     *  AppleHDADriver::logTags original method
     */
    mach_vm_address_t orgLogTags {0};
    
    /**
     *  Prototype of orgExecuteVerb
     */
    using t_ExecuteVerb = IOReturn (*)(void *, uint16_t, uint16_t, uint16_t, unsigned int *, bool);
    
    /**
     *  Original executeVerb function
     */
    t_ExecuteVerb orgExecuteVerb {};
    
    static const OSNumber* retrieveSpoofedGFXHDACodecID(IORegistryEntry* HDAU);
    static const OSNumber* retrieveSpoofedHDACodecID(IORegistryEntry* IOHDACodecDevice);
    static void* wrapCreateAppleGFXHDAFunctionGroup(void* codecID);
    static void* wrapCreateAppleHDAFunctionGroup(void* codecID);
    static void* wrapCreateAppleGFXHDAWidget(void* codecID);
    static void* wrapCreateAppleHDAWidget(void* codecID);
    mach_vm_address_t orgCreateAppleGFXHDAFunctionGroup {0};
    mach_vm_address_t orgCreateAppleHDAFunctionGroup {0};
    mach_vm_address_t orgCreateAppleGFXHDAWidget {0};
    mach_vm_address_t orgCreateAppleHDAWidget {0};
    
    /**
     *  AppleHDADriver::startAction original method
     */
    static int wrapStartAction(AppleHDADriver *that);
    
    uint32_t orgLayoutID = 0;
    bool layoutIDSubstituted = false;
    
    /**
     *  Original startAction function
     */
    mach_vm_address_t orgStartAction {0};
    
    /**
     *  AppleHDADriver::completeStart original method
     */
    static uint wrapCompleteStart(AppleHDADriver *that);
    
    /**
     *  Original completeStart function
     */
    mach_vm_address_t orgCompleteStart {0};
    
    /**
     * Current progress mask
     */
    struct ProcessingIOHDAFamilyState {
        enum {
            NothingReady = 0,
            HDAPatched = 2,
            EverythingDone = HDAPatched,
        };
    };
    
    struct ProcessingAppleHDAControllerState {
        enum {
            NothingReady = 0,
            HDAPatched = 2,
            EverythingDone = HDAPatched,
        };
    };
    
    struct ProcessingAppleGFXHDAState {
        enum {
            NothingReady = 0,
            HDAPatched = 2,
            EverythingDone = HDAPatched,
        };
    };
    
    struct ProcessingAppleHDAState {
        enum {
            NothingReady = 0,
            HDAPatched = 2,
            EverythingDone = HDAPatched,
        };
    };

    int progressIOHDAFamilyState {ProcessingIOHDAFamilyState::NothingReady};
    int progressAppleHDAControllerState {ProcessingAppleHDAControllerState::NothingReady};
    int progressAppleGFXHDAState {ProcessingAppleGFXHDAState::NothingReady};
    int progressAppleHDAState {ProcessingAppleHDAState::NothingReady};
};

#endif /* kern_hdawake_hpp */
