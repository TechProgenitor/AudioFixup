//
//  kern_setup.hpp
//  AudioFixup
//
//  Copyright © 2026 TechProgenitor. All rights reserved.
//

#ifndef kern_setup_hpp
#define kern_setup_hpp

#include "kern_codecinfo.hpp"
#include "kern_displaychangedelay.hpp"
#include "kern_hdawake.hpp"

class AUDIOFIXUP {
public:
	void init();
	void deinit();

private:
	/**
	 *  Private self instance for callbacks
	 */
	static AUDIOFIXUP *callbackAudio;
    
    void renameAudioDevices();
    
    /**
     * Patch kext if needed and prepare other patches
     *
     * @param patcher KernelPatcher instance
     * @param index   kinfo handle
     * @param address kinfo load address
     * @param size    kinfo memory size
     */
    void applyPatches(KernelPatcher &patcher, size_t index,
                     mach_vm_address_t address, size_t size);

	/**
	 *  Codec Info fixes instance
	 */
	CodecInfo cdi;
    
    /**
     *  Display Change Delay fixes instance
     */
    DISPLAYCHANGEDELAY dcd;
    
    /**
     *  Power state fixes instance
     */
    HDAWAKE wak;
};

#endif /* kern_setup_hpp */
