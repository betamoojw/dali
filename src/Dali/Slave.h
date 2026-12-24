#pragma once
#include <array>
#include "Dali/Platform.h"
#include "Dali/Frame.h"
#include "Dali/DeviceTypes/Base.h"
#include "Dali/DataLinkLayer/Base.h"
#include "Dali/BusUnitInfo.h"
#include "Dali/MemoryBanks/Base.h"
#include "Dali/MemoryBanks/Bank0.h"
#include "Dali/Storage/Base.h"

#ifndef DALI_MAX_DEVICE_TYPES
#define DALI_MAX_DEVICE_TYPES 4
#endif

#ifndef DALI_MAX_MEMORY_BANKS
/** Memory banks in addition to the built-in bank 0. */
#define DALI_MAX_MEMORY_BANKS 4
#endif

#ifndef DALI_NVM_SAVE_DELAY_US
/** Changed non-volatile values are saved after this time without further changes (max. 30 s, IEC 62386-102 9.17). */
#define DALI_NVM_SAVE_DELAY_US 2000000UL
#endif

namespace Dali
{
    /**
     * A DALI slave (control gear) on a bus.
     * The DataLinkLayer is not owned by the slave. Pass the same instance to
     * several slaves so that they share one bus.
     * Device types (DT6, DT7, ...) are attached with addDeviceType().
     */
    class Slave
    {
      public:
        /** Initialisation state for addressing (IEC 62386-102 9.14). */
        enum class InitialisationState : uint8_t
        {
            Disabled,  // normal operation, addressing commands are ignored
            Enabled,   // after INITIALISE, takes part in the search
            Withdrawn, // after WITHDRAW, no longer answers COMPARE
        };

      private:
        DataLinkLayer::Base &_dll;

        /** Short address 0-63, DALI_SHORT_ADDRESS_NONE (0xFF) if not assigned. */
        uint8_t _shortAddress = DALI_SHORT_ADDRESS_NONE;
        /** Long (random) address, 24 bit used (0x000000-0xFFFFFE). */
        uint32_t _longAddress = DALI_LONG_ADDRESS_NONE;
        /** Group membership, bit n = group n (0-15). */
        uint16_t _groups = 0;

        InitialisationState _initialisationState = InitialisationState::Disabled;
        unsigned long _initialisationStart = 0;
        /** Search address for COMPARE, WITHDRAW, PROGRAM/QUERY SHORT ADDRESS, 24 bit. */
        uint32_t _searchAddress = 0xFFFFFF;

        uint8_t _actualLevel = 0;
        uint8_t _powerOnLevel = 254;
        uint8_t _physicalMinLevel = 1;
        uint8_t _minLevel = 1;
        uint8_t _maxLevel = 254;
        uint8_t _systemFailureLevel = 254;
        /** Fade time 0-15 and fade rate 1-15 (IEC 62386-102 9.5). Only stored and queried, there is no fading yet. */
        uint8_t _fadeTime = 0;
        uint8_t _fadeRate = 7;
        /** Extended fade time: multiplier (0-4) in bits 6-4, base (0-15) in bits 3-0, as in DTR0 (9.5.4). */
        uint8_t _extendedFadeTime = 0;
        /** Levels of the scenes 0-15, SCENE_LEVEL_NONE (MASK) if the slave is not part of the scene. */
        std::array<uint8_t, 16> _sceneLevels;

        uint8_t _dtr0 = 0;
        uint8_t _dtr1 = 0;
        uint8_t _dtr2 = 0;

        /** Device types, sorted ascending by type. */
        std::array<DeviceTypes::Base *, DALI_MAX_DEVICE_TYPES> _deviceTypes{};
        uint8_t _deviceTypeCount = 0;
        /** Index for QUERY NEXT DEVICE TYPE. */
        uint8_t _nextDeviceTypeIndex = 0;
        /** From ENABLE DEVICE TYPE, only valid for the next frame. */
        uint8_t _enabledDeviceType = DEVICE_TYPE_NONE;

        /** Send twice: first frame of a config command. */
        bool _repeatPending = false;
        unsigned long _repeatData = 0;
        uint8_t _repeatDeviceType = DEVICE_TYPE_NONE;
        unsigned long _repeatTime = 0;

        /** Memory bank 0 (mandatory, read-only). */
        MemoryBanks::Bank0 _bank0;
        /** Further memory banks (1, 2-199, 200-255). */
        std::array<MemoryBanks::Base *, DALI_MAX_MEMORY_BANKS> _memoryBanks{};
        uint8_t _memoryBankCount = 0;
        /** writeEnableState (IEC 62386-102 9.10.6.1), set by ENABLE WRITE MEMORY. */
        bool _writeEnabled = false;

        Storage::Base *_storage = nullptr;
        /** A memory bank, a device type, a scene or an NVM variable has unsaved changes since _nvmChangeTime. */
        bool _nvmPending = false;
        unsigned long _nvmChangeTime = 0;
        /** An NVM variable (short/long address, groups, levels) changed since the last save. */
        bool _nvmVariablesDirty = false;
        /** A scene level changed since the last save. */
        bool _scenesDirty = false;

        void receivedFrame(Frame frame);
        /** Checks the address byte of a forward frame. true: frame is for this slave, false: ignore it. */
        bool isAddressed(const Frame &frame) const;

        void handleSpecialCommand(const Frame &frame, uint8_t command, uint8_t data);
        /** INITIALISE, RANDOMISE, COMPARE, ... (only in initialisation state). */
        void handleAddressingCommand(const Frame &frame, uint8_t command, uint8_t data);
        void handleCommand(const Frame &frame, uint8_t command, uint8_t enabledDeviceType);
        void handleExtendedCommand(const Frame &frame, uint8_t command, uint8_t enabledDeviceType);
        /** Config commands must be received twice within 100 ms. true on the second frame. */
        bool confirmRepeated(const Frame &frame, uint8_t deviceType);
        void answer(uint8_t value);

        void setLevel(uint8_t level);
        /** GO TO SCENE. */
        void goToScene(uint8_t scene);
        /** Clamps a level for DAPC (0 stays 0). */
        uint8_t limitLevel(uint8_t level) const;
        DeviceTypes::Base *findDeviceType(uint8_t type) const;

        /** READ MEMORY LOCATION (DTR1, DTR0). */
        void readMemoryLocation();
        /** WRITE MEMORY LOCATION (- NO REPLY) (DTR1, DTR0, data). */
        void writeMemoryLocation(uint8_t data, bool reply);
        /** RESET MEMORY BANK (DTR0). */
        void resetMemoryBanks();
        /** Remembers a change of non-volatile memory bank content for the deferred save. */
        void checkMemoryBankDirty(MemoryBanks::Base &bank);
        void memoryBankKey(const MemoryBanks::Base &bank, char *key, size_t size) const;
        void loadMemoryBanks();
        void deviceTypeKey(const DeviceTypes::Base &deviceType, char *key, size_t size) const;
        /** Loads the non-volatile values of the device types. Call before DeviceTypes::Base::init(). */
        void loadDeviceTypes();
        /** Starts (or restarts) the delay of the deferred save. */
        void scheduleSave();
        /** Schedules a save if a memory bank or device type has changes that are not scheduled yet. */
        void checkDirty();
        /** Saves the changed NVM variables, scenes, device type values and memory banks. */
        void saveNonVolatile();

        /**
         * NVM variables of IEC 62386-102 Table 16 that are implemented so far, stored as one record "g<index>nvm".
         * Layout (version NVM_VERSION): short address, long address (3 bytes, MSB first), groups (2 bytes, MSB first),
         * power on level, min level, max level, system failure level, fade time, fade rate, extended fade time.
         * Increment NVM_VERSION when the layout changes. Version 1 (the first 9 bytes) is still loaded.
         */
        static constexpr uint8_t NVM_VERSION = 2;
        static constexpr size_t NVM_SIZE = 13;
        static constexpr size_t NVM_SIZE_V1 = 9;
        void nvmKey(char *key, size_t size) const;
        /** true if a valid record was loaded. Missing or invalid data: the variables keep their default values. */
        bool loadNvmVariables();
        bool saveNvmVariables();
        /** Remembers a change of an NVM variable for the deferred save. */
        void nvmVariableChanged();

        /**
         * Scene levels, stored as a separate record "g<index>scn" (16 bytes, scene 0 first), so that a damaged
         * scene record does not affect the short address and groups.
         */
        static constexpr uint8_t SCENES_VERSION = 1;
        void scenesKey(char *key, size_t size) const;
        /** Missing or invalid data: the slave is not part of any scene. */
        void loadScenes();
        bool saveScenes();
        /** Sets a scene level, marks the record dirty if the value changes. */
        void sceneLevel(uint8_t scene, uint8_t level);

        // Setters of the NVM variables: mark the record dirty if the value changes
        void shortAddress(uint8_t address);
        void longAddress(uint32_t address);
        void groups(uint16_t groups);
        void powerOnLevel(uint8_t level);
        void minLevel(uint8_t level);
        void maxLevel(uint8_t level);
        /** Sets one byte NVM variable, marks the record dirty if the value changes. */
        void nvmByte(uint8_t &variable, uint8_t value);
        void generateLongAddress();

      public:
        /** No short address assigned (MASK). */
        static constexpr uint8_t DALI_SHORT_ADDRESS_NONE = 0xFF;
        /** No long address (MASK). Not a valid random address. */
        static constexpr uint32_t DALI_LONG_ADDRESS_NONE = 0xFFFFFF;
        /** No device type enabled. */
        static constexpr uint8_t DEVICE_TYPE_NONE = 0xFF;
        /** Not part of the scene (MASK). */
        static constexpr uint8_t SCENE_LEVEL_NONE = 0xFF;

        /**
         * dll: data link layer, not owned; pass the same instance to all slaves of a bus.
         * busUnit: bus unit (physical device) this slave belongs to, shown in memory bank 0 (IEC 62386-102 9.10.7),
         * shared by all slaves of the device and must outlive them.
         * index: index of this slave in the bus unit (0 to busUnit.controlGearUnits - 1), shown in memory bank 0
         * (location 0x1A), also used for the storage keys and the log messages. Must be unique per bus unit.
         */
        Slave(DataLinkLayer::Base &dll, const BusUnitInfo &busUnit, uint8_t index);

        /** Attaches a device type. Call before init(). false if DALI_MAX_DEVICE_TYPES is reached or the type exists. */
        bool addDeviceType(DeviceTypes::Base &deviceType);

        /** Bus unit (physical device) this slave belongs to. */
        const BusUnitInfo &busUnit() const { return _bank0.busUnit(); }
        /** Index of this slave in the bus unit. */
        uint8_t index() const { return _bank0.index(); }

        /**
         * Attaches a memory bank (number 1-255). Call before init() (or from DeviceTypes::Base::init()).
         * false if DALI_MAX_MEMORY_BANKS is reached or the number exists.
         * A bank with shared() = true (common for all logical units) can be attached to several slaves.
         */
        bool addMemoryBank(MemoryBanks::Base &bank);
        /** Memory bank with this number (0 = built-in bank 0), nullptr if not implemented. */
        MemoryBanks::Base *memoryBank(uint8_t number);

        /**
         * Non-volatile storage for the NVM variables (short/long address, groups, levels), scenes, device types and memory banks.
         * Optional, call before init(). One storage can be used by all slaves; they need different indexes.
         */
        void storage(Storage::Base &storage) { _storage = &storage; }
        /** Saves unsaved changes now, e.g. before a planned restart. */
        void flush();

        /**
         * Registers the slave with the DataLinkLayer, loads the NVM variables and memory banks from the storage
         * and sets the power on level. Without stored data a new random long address is generated.
         * Call once after dll.init().
         */
        void init();
        /** Slave specific processing: ends the initialisation state after 15 min, calls process() of the outputs of all device types. dll.process() must be called separately (once per bus). */
        void process();

        uint8_t shortAddress() const { return _shortAddress; }

        uint32_t longAddress() const { return _longAddress; }

        uint16_t groups() const { return _groups; }

        InitialisationState initialisationState() const { return _initialisationState; }
        uint32_t searchAddress() const { return _searchAddress; }

        uint8_t actualLevel() const { return _actualLevel; }
        uint8_t powerOnLevel() const { return _powerOnLevel; }
        uint8_t minLevel() const { return _minLevel; }
        uint8_t maxLevel() const { return _maxLevel; }
        uint8_t systemFailureLevel() const { return _systemFailureLevel; }
        uint8_t fadeTime() const { return _fadeTime; }
        uint8_t fadeRate() const { return _fadeRate; }
        uint8_t extendedFadeTime() const { return _extendedFadeTime; }
        /** Level of a scene (0-15), SCENE_LEVEL_NONE if the slave is not part of it. */
        uint8_t sceneLevel(uint8_t scene) const { return scene < _sceneLevels.size() ? _sceneLevels[scene] : SCENE_LEVEL_NONE; }

        uint8_t dtr0() const { return _dtr0; }
        uint8_t dtr1() const { return _dtr1; }
        uint8_t dtr2() const { return _dtr2; }
        // For device types whose commands change the DTRs (e.g. DT8 QUERY COLOUR VALUE)
        void dtr0(uint8_t value) { _dtr0 = value; }
        void dtr1(uint8_t value) { _dtr1 = value; }
        void dtr2(uint8_t value) { _dtr2 = value; }

        bool writeEnabled() const { return _writeEnabled; }
    };
}; // namespace Dali
