#include "Slave.h"
#include "Dali/Commands.h"
#include <stdio.h>

namespace Dali
{
    // Address bytes of special commands used here (101CCCC1 / 110CCCC1)
    static constexpr uint8_t SPECIAL_TERMINATE = 0xA1;
    static constexpr uint8_t SPECIAL_SET_DTR0 = 0xA3;
    static constexpr uint8_t SPECIAL_INITIALISE = 0xA5;
    static constexpr uint8_t SPECIAL_RANDOMISE = 0xA7;
    static constexpr uint8_t SPECIAL_COMPARE = 0xA9;
    static constexpr uint8_t SPECIAL_WITHDRAW = 0xAB;
    static constexpr uint8_t SPECIAL_SEARCHADDRH = 0xB1;
    static constexpr uint8_t SPECIAL_SEARCHADDRM = 0xB3;
    static constexpr uint8_t SPECIAL_SEARCHADDRL = 0xB5;
    static constexpr uint8_t SPECIAL_PROGRAM_SHORT_ADDRESS = 0xB7;
    static constexpr uint8_t SPECIAL_VERIFY_SHORT_ADDRESS = 0xB9;
    static constexpr uint8_t SPECIAL_QUERY_SHORT_ADDRESS = 0xBB;
    static constexpr uint8_t SPECIAL_ENABLE_DEVICE_TYPE = 0xC1;
    static constexpr uint8_t SPECIAL_SET_DTR1 = 0xC3;
    static constexpr uint8_t SPECIAL_SET_DTR2 = 0xC5;
    static constexpr uint8_t SPECIAL_WRITE_MEMORY_LOCATION = 0xC7;
    static constexpr uint8_t SPECIAL_WRITE_MEMORY_LOCATION_NO_REPLY = 0xC9;

    static constexpr uint8_t YES = 0xFF;
    static constexpr unsigned long REPEAT_TIMEOUT_US = 100000;              // send twice within 100 ms
    static constexpr unsigned long INITIALISATION_TIMEOUT_US = 900000000UL; // initialisation state ends after 15 min

    Slave::Slave(DataLinkLayer::Base &dll, const BusUnitInfo &busUnit, uint8_t index)
        : _dll(dll), _bank0(busUnit, index)
    {
        _sceneLevels.fill(SCENE_LEVEL_NONE);
    }

    bool Slave::addDeviceType(DeviceTypes::Base &deviceType)
    {
        if (_deviceTypeCount >= _deviceTypes.size()) return false;
        if (findDeviceType(deviceType.type())) return false;

        // insert sorted ascending (QUERY NEXT DEVICE TYPE reports in ascending order)
        uint8_t i = _deviceTypeCount;
        while (i > 0 && _deviceTypes[i - 1]->type() > deviceType.type())
        {
            _deviceTypes[i] = _deviceTypes[i - 1];
            i--;
        }
        _deviceTypes[i] = &deviceType;
        _deviceTypeCount++;
        return true;
    }

    bool Slave::addMemoryBank(MemoryBanks::Base &bank)
    {
        if (bank.number() == 0) return false; // bank 0 is built in
        if (_memoryBankCount >= _memoryBanks.size()) return false;
        if (memoryBank(bank.number())) return false;
        _memoryBanks[_memoryBankCount++] = &bank;
        return true;
    }

    MemoryBanks::Base *Slave::memoryBank(uint8_t number)
    {
        if (number == 0) return &_bank0;
        for (uint8_t i = 0; i < _memoryBankCount; i++)
            if (_memoryBanks[i]->number() == number) return _memoryBanks[i];
        return nullptr;
    }

    DeviceTypes::Base *Slave::findDeviceType(uint8_t type) const
    {
        for (uint8_t i = 0; i < _deviceTypeCount; i++)
            if (_deviceTypes[i]->type() == type) return _deviceTypes[i];
        return nullptr;
    }

    void Slave::init()
    {
        // NVM variables first: the power on level below and the device types depend on them
        if (!loadNvmVariables()) generateLongAddress(); // no stored data (factory state)
        _nvmVariablesDirty = false;                      // loaded or generated values need no save
        loadScenes();
        loadDeviceTypes();
        DALI_LOGI("Slave<%u>: long address 0x%06lX, short address %u", (unsigned)index(), (unsigned long)_longAddress,
                  (unsigned)_shortAddress);

        // power on: go to power on level, device types initialise their outputs with it
        _actualLevel = limitLevel(_powerOnLevel);
        for (uint8_t i = 0; i < _deviceTypeCount; i++)
        {
            _deviceTypes[i]->init(*this);
            DALI_LOGI("Slave<%u>: device type %u", (unsigned)index(), (unsigned)_deviceTypes[i]->type());
        }

        // memory banks: number of the last bank in bank 0, power on values, content from the storage
        uint8_t lastBank = 0;
        for (uint8_t i = 0; i < _memoryBankCount; i++)
            if (_memoryBanks[i]->number() > lastBank) lastBank = _memoryBanks[i]->number();
        _bank0.lastBank(lastBank);
        _bank0.powerOn();
        for (uint8_t i = 0; i < _memoryBankCount; i++) _memoryBanks[i]->powerOn();
        loadMemoryBanks();
        _writeEnabled = false;

        _dll.registerMonitor([this](Frame frame) { this->receivedFrame(frame); });
    }

    void Slave::generateLongAddress()
    {
        // 0xFFFFFF is MASK and must not be used as random address
        uint32_t address;
        do
        {
            address = daliRandom32() & 0xFFFFFF;
        } while (address == DALI_LONG_ADDRESS_NONE);
        longAddress(address);
    }

    void Slave::shortAddress(uint8_t address)
    {
        if (address == _shortAddress) return;
        _shortAddress = address;
        nvmVariableChanged();
    }

    void Slave::longAddress(uint32_t address)
    {
        address &= 0xFFFFFF;
        if (address == _longAddress) return;
        _longAddress = address;
        nvmVariableChanged();
    }

    void Slave::groups(uint16_t groups)
    {
        if (groups == _groups) return;
        _groups = groups;
        nvmVariableChanged();
    }

    void Slave::nvmByte(uint8_t &variable, uint8_t value)
    {
        if (value == variable) return;
        variable = value;
        nvmVariableChanged();
    }

    void Slave::sceneLevel(uint8_t scene, uint8_t level)
    {
        if (level == _sceneLevels[scene]) return;
        _sceneLevels[scene] = level;
        if (!_storage) return; // nothing to save to
        _scenesDirty = true;
        scheduleSave();
    }

    void Slave::powerOnLevel(uint8_t level) { nvmByte(_powerOnLevel, level); }
    void Slave::minLevel(uint8_t level) { nvmByte(_minLevel, level); }
    void Slave::maxLevel(uint8_t level) { nvmByte(_maxLevel, level); }

    void Slave::process()
    {
        if (_initialisationState != InitialisationState::Disabled &&
            (micros() - _initialisationStart) > INITIALISATION_TIMEOUT_US)
        {
            _initialisationState = InitialisationState::Disabled;
            DALI_LOGI("Slave<%u>: initialisation state ended (timeout)", (unsigned)index());
        }

        for (uint8_t i = 0; i < _deviceTypeCount; i++)
        {
            Outputs::Base *output = _deviceTypes[i]->output();
            if (output) output->process();
            _deviceTypes[i]->process(*this);
        }

        // device type values, memory bank content changed by the device (e.g. measurements), not via the bus
        checkDirty();

        // Deferred save of changed non-volatile values (IEC 62386-102 9.17): after DALI_NVM_SAVE_DELAY_US
        // without further changes and only while the bus is idle (writing the flash can stall the CPU, e.g. on the RP2040).
        if (_nvmPending && (micros() - _nvmChangeTime) >= DALI_NVM_SAVE_DELAY_US && !_dll.busy())
            saveNonVolatile();
    }

    void Slave::receivedFrame(Frame frame)
    {
        // Errors (incl. collisions) of frames sent on this bus are not processed.
        if (frame.flags & DALI_FRAME_ERROR)
        {
            DALI_LOGD("Slave<%u>: dropped frame 0x%08lX (size: %u, flags: 0x%02X)",
                      (unsigned)index(),
                      (unsigned long)frame.data,
                      (unsigned)frame.size,
                      (unsigned)frame.flags);
            return;
        }

        // backward frames (answers) are not for control gear
        if (frame.size == 8) return;

        // Send twice (IEC 62386-101 9.4): only two consecutive identical forward frames form a pair.
        // Any other forward frame in between breaks it, also ENABLE DEVICE TYPE, frames to other
        // control gear and 24 bit frames.
        if (_repeatPending && (frame.size != 16 || frame.data != _repeatData))
            _repeatPending = false;

        // 24 bit frames (control devices) are not accepted and do not affect ENABLE DEVICE TYPE.
        if (frame.size != 16) return;

        const uint8_t address = (frame.data >> 8) & 0xFF;
        const uint8_t data = frame.data & 0xFF;
        const bool special = (address & 0xE1) == 0xA1 || (address & 0xE1) == 0xC1;

        // Frames to other control gear are not accepted (IEC 62386-102 9.7.1) and keep ENABLE DEVICE TYPE.
        if (!isAddressed(frame))
        {
            DALI_LOGD("Slave<%u>: ignored frame 0x%08lX (size: %u, flags: 0x%02X)",
                      (unsigned)index(),
                      (unsigned long)frame.data,
                      (unsigned)frame.size,
                      (unsigned)frame.flags);
            return;
        }

        DALI_LOGI("Slave<%u>: Frame 0x%08lX (size: %u, flags: 0x%02X, ts: %lu)",
               (unsigned)index(),
               (unsigned long)frame.data,
               (unsigned)frame.size,
               (unsigned)frame.flags,
               (unsigned long)frame.timestamp);

        // ENABLE DEVICE TYPE is valid for the next accepted command only (IEC 62386-102 11.7.14).
        // Special commands are accepted by all control gear, so e.g. a DTR0 between EDT and the
        // command cancels it. ENABLE DEVICE TYPE itself sets it again, the first frame of a
        // send-twice extended command keeps it (handleExtendedCommand).
        const uint8_t enabledDeviceType = _enabledDeviceType;
        _enabledDeviceType = DEVICE_TYPE_NONE;

        // writeEnableState is set to DISABLED by every accepted command except the ones needed for
        // writing (IEC 62386-102 9.10.6.1): DTR0/1/2, WRITE MEMORY LOCATION (- NO REPLY) and QUERY CONTENT DTR0/1/2.
        // ENABLE WRITE MEMORY sets it again (second frame), READ MEMORY LOCATION disables it as well.
        if (special)
        {
            if (address != SPECIAL_SET_DTR0 && address != SPECIAL_SET_DTR1 && address != SPECIAL_SET_DTR2 &&
                address != SPECIAL_WRITE_MEMORY_LOCATION && address != SPECIAL_WRITE_MEMORY_LOCATION_NO_REPLY)
                _writeEnabled = false;
        }
        else if ((address & 0x01) == 0 || (data != QUERY_DTR && data != QUERY_DTR1 && data != QUERY_DTR2))
            _writeEnabled = false;

        if (special)
            handleSpecialCommand(frame, address, data);
        else if ((address & 0x01) == 0)
        {
            // YAAAAAA0: direct arc power control, 0xFF (MASK) = stop fading
            if (data != 0xFF) setLevel(limitLevel(data));
        }
        else if (data >= 224)
            handleExtendedCommand(frame, data, enabledDeviceType);
        else
            handleCommand(frame, data, enabledDeviceType);
    }

    void Slave::handleSpecialCommand(const Frame &frame, uint8_t command, uint8_t data)
    {
        switch (command)
        {
            case SPECIAL_TERMINATE:
            case SPECIAL_INITIALISE:
            case SPECIAL_RANDOMISE:
            case SPECIAL_COMPARE:
            case SPECIAL_WITHDRAW:
            case SPECIAL_SEARCHADDRH:
            case SPECIAL_SEARCHADDRM:
            case SPECIAL_SEARCHADDRL:
            case SPECIAL_PROGRAM_SHORT_ADDRESS:
            case SPECIAL_VERIFY_SHORT_ADDRESS:
            case SPECIAL_QUERY_SHORT_ADDRESS:
                handleAddressingCommand(frame, command, data);
                break;

            case SPECIAL_SET_DTR0:
                _dtr0 = data;
                break;
            case SPECIAL_SET_DTR1:
                _dtr1 = data;
                break;
            case SPECIAL_SET_DTR2:
                _dtr2 = data;
                break;
            case SPECIAL_ENABLE_DEVICE_TYPE:
                _enabledDeviceType = data;
                break;
            case SPECIAL_WRITE_MEMORY_LOCATION:
                writeMemoryLocation(data, true);
                break;
            case SPECIAL_WRITE_MEMORY_LOCATION_NO_REPLY:
                writeMemoryLocation(data, false);
                break;
            default:
                // TODO: PING, PHYSICAL SELECTION
                break;
        }
    }

    void Slave::handleAddressingCommand(const Frame &frame, uint8_t command, uint8_t data)
    {
        if (command == SPECIAL_INITIALISE)
        {
            // send twice; data: 0x00 = all, 0xFF = without short address, 0AAAAAA1 = this short address
            if (!confirmRepeated(frame, DEVICE_TYPE_NONE)) return;

            bool selected = false;
            if (data == 0x00)
                selected = true;
            else if (data == 0xFF)
                selected = _shortAddress == DALI_SHORT_ADDRESS_NONE;
            else if ((data & 0x81) == 0x01)
                selected = _shortAddress != DALI_SHORT_ADDRESS_NONE && (data >> 1) == _shortAddress;

            // not selected: no change, the timer is not restarted either (IEC 62386-102 11.7.4)
            if (!selected) return;

            // DISABLED -> ENABLED, WITHDRAWN stays WITHDRAWN; the 15 min timer restarts (9.14.2)
            if (_initialisationState == InitialisationState::Disabled) _initialisationState = InitialisationState::Enabled;
            _initialisationStart = micros();
            DALI_LOGI("Slave<%u>: initialisation state enabled", (unsigned)index());
            return;
        }

        // all other addressing commands only in initialisation state
        if (_initialisationState == InitialisationState::Disabled) return;

        switch (command)
        {
            case SPECIAL_TERMINATE:
                _initialisationState = InitialisationState::Disabled;
                break;

            case SPECIAL_RANDOMISE:
                // send twice
                if (!confirmRepeated(frame, DEVICE_TYPE_NONE)) return;
                generateLongAddress();
                DALI_LOGI("Slave<%u>: new long address 0x%06lX", (unsigned)index(), (unsigned long)_longAddress);
                break;

            case SPECIAL_COMPARE:
                if (_initialisationState == InitialisationState::Enabled && _longAddress <= _searchAddress) answer(YES);
                break;

            case SPECIAL_WITHDRAW:
                if (_initialisationState == InitialisationState::Enabled && _longAddress == _searchAddress)
                    _initialisationState = InitialisationState::Withdrawn;
                break;

            case SPECIAL_SEARCHADDRH:
                _searchAddress = (_searchAddress & 0x00FFFF) | ((uint32_t)data << 16);
                break;
            case SPECIAL_SEARCHADDRM:
                _searchAddress = (_searchAddress & 0xFF00FF) | ((uint32_t)data << 8);
                break;
            case SPECIAL_SEARCHADDRL:
                _searchAddress = (_searchAddress & 0xFFFF00) | data;
                break;

            case SPECIAL_PROGRAM_SHORT_ADDRESS:
                if (_longAddress != _searchAddress) break;
                if (data == 0xFF)
                    shortAddress(DALI_SHORT_ADDRESS_NONE);
                else if ((data & 0x81) == 0x01) // 0AAAAAA1
                    shortAddress(data >> 1);
                break;

            case SPECIAL_VERIFY_SHORT_ADDRESS:
                // also in WITHDRAWN, without comparing the search address (11.7.12)
                if ((data & 0x81) == 0x01 && _shortAddress == (data >> 1)) answer(YES);
                break;

            case SPECIAL_QUERY_SHORT_ADDRESS:
                if (_longAddress != _searchAddress) break;
                answer(_shortAddress == DALI_SHORT_ADDRESS_NONE ? 0xFF : (uint8_t)((_shortAddress << 1) | 0x01));
                break;

            default:
                break;
        }
    }

    void Slave::handleCommand(const Frame &frame, uint8_t command, uint8_t enabledDeviceType)
    {
        // Configuration commands 32-129 must be received twice
        if (command >= DEVICE_RESET && command <= ENABLE_WRITE_MEMORY && !confirmRepeated(frame, DEVICE_TYPE_NONE)) return;

        if (command >= ADD_TO_GROUP && command < ADD_TO_GROUP + 16)
        {
            groups(_groups | (1 << (command - ADD_TO_GROUP)));
            return;
        }
        if (command >= REMOVE_FROM_GROUP && command < REMOVE_FROM_GROUP + 16)
        {
            groups(_groups & ~(1 << (command - REMOVE_FROM_GROUP)));
            return;
        }
        if (command >= GO_TO_SCENE && command < GO_TO_SCENE + 16)
        {
            goToScene(command - GO_TO_SCENE);
            return;
        }
        if (command >= DTR_AS_SCENE && command < DTR_AS_SCENE + 16)
        {
            const uint8_t scene = command - DTR_AS_SCENE;
            sceneLevel(scene, _dtr0);
            for (uint8_t i = 0; i < _deviceTypeCount; i++) _deviceTypes[i]->sceneStored(*this, scene);
            return;
        }
        if (command >= REMOVE_FROM_SCENE && command < REMOVE_FROM_SCENE + 16)
        {
            const uint8_t scene = command - REMOVE_FROM_SCENE;
            sceneLevel(scene, SCENE_LEVEL_NONE);
            for (uint8_t i = 0; i < _deviceTypeCount; i++) _deviceTypes[i]->sceneRemoved(*this, scene);
            return;
        }
        if (command >= QUERY_SCENE_LEVEL && command < QUERY_SCENE_LEVEL + 16)
        {
            const uint8_t scene = command - QUERY_SCENE_LEVEL;
            for (uint8_t i = 0; i < _deviceTypeCount; i++) _deviceTypes[i]->sceneQueried(*this, scene);
            answer(_sceneLevels[scene]);
            return;
        }

        switch (command)
        {
            case OFF:
                setLevel(0);
                break;
            case STEP_UP:
                if (_actualLevel != 0 && _actualLevel < _maxLevel) setLevel(_actualLevel + 1);
                break;
            case STEP_DOWN:
                if (_actualLevel != 0 && _actualLevel > _minLevel) setLevel(_actualLevel - 1);
                break;
            case RECALL_MAX:
                setLevel(_maxLevel);
                break;
            case RECALL_MIN:
                setLevel(_minLevel);
                break;
            case STEP_DOWN_AND_OFF:
                if (_actualLevel == 0) break;
                setLevel(_actualLevel <= _minLevel ? 0 : _actualLevel - 1);
                break;
            case ON_AND_STEP_UP:
                if (_actualLevel == 0)
                    setLevel(_minLevel);
                else if (_actualLevel < _maxLevel)
                    setLevel(_actualLevel + 1);
                break;

            case DEVICE_RESET:
                for (uint8_t i = 0; i < _deviceTypeCount; i++) _deviceTypes[i]->reset(*this);
                minLevel(_physicalMinLevel);
                maxLevel(254);
                powerOnLevel(254);
                nvmByte(_systemFailureLevel, 254);
                nvmByte(_fadeTime, 0);
                nvmByte(_fadeRate, 7);
                nvmByte(_extendedFadeTime, 0);
                groups(0);
                for (uint8_t i = 0; i < _sceneLevels.size(); i++) sceneLevel(i, SCENE_LEVEL_NONE);
                longAddress(DALI_LONG_ADDRESS_NONE);
                setLevel(254);
                break;
            case RESET_MEM:
                resetMemoryBanks();
                break;
            case ENABLE_WRITE_MEMORY:
                _writeEnabled = true;
                break;
            case READ_MEMORY_LOCATION:
                readMemoryLocation();
                break;
            case ARC_TO_DTR:
                _dtr0 = _actualLevel;
                break;
            case DTR_AS_MAX:
            {
                uint8_t level = _dtr0;
                if (level < _minLevel) level = _minLevel;
                if (level > 254) level = 254;
                maxLevel(level);
                if (_actualLevel > _maxLevel) setLevel(_maxLevel);
                break;
            }
            case DTR_AS_MIN:
            {
                uint8_t level = _dtr0;
                if (level < _physicalMinLevel) level = _physicalMinLevel;
                if (level > _maxLevel) level = _maxLevel;
                minLevel(level);
                if (_actualLevel != 0 && _actualLevel < _minLevel) setLevel(_minLevel);
                break;
            }
            case DTR_AS_POWER_ON:
                powerOnLevel(_dtr0);
                break;
            case DTR_AS_FAIL:
                nvmByte(_systemFailureLevel, _dtr0); // 255 (MASK): no change of the level on a bus failure
                break;
            case DTR_AS_FADE_TIME:
                nvmByte(_fadeTime, _dtr0 > 15 ? 15 : _dtr0);
                break;
            case DTR_AS_FADE_RATE:
                nvmByte(_fadeRate, _dtr0 > 15 ? 15 : (_dtr0 == 0 ? 1 : _dtr0));
                break;
            case DTR_AS_EXT_FADE_TIME:
                // multiplier 0-4 (bits 6-4), base 0-15 (bits 3-0); other values: 0 (9.5.4)
                nvmByte(_extendedFadeTime, _dtr0 > 0x4F ? 0 : _dtr0);
                break;
            case DTR_AS_SHORT:
                if (_dtr0 == 0xFF)
                    shortAddress(DALI_SHORT_ADDRESS_NONE);
                else if ((_dtr0 & 0x81) == 0x01) // 0AAAAAA1
                    shortAddress(_dtr0 >> 1);
                break;

            case QUERY_STATUS:
            {
                uint8_t status = 0;
                if (_actualLevel != 0) status |= 0x04;                          // bit 2: lamp on
                if (_shortAddress == DALI_SHORT_ADDRESS_NONE) status |= 0x40; // bit 6: short address is MASK
                answer(status);
                break;
            }
            case QUERY_CONTROL_GEAR:
                answer(YES);
                break;
            case QUERY_MISSING_SHORT:
                if (_shortAddress == DALI_SHORT_ADDRESS_NONE) answer(YES);
                break;
            case QUERY_VERSION:
                answer(MemoryBanks::Bank0::VERSION_102); // same value as memory bank 0, location 0x16
                break;
            case QUERY_DTR:
                answer(_dtr0);
                break;
            case QUERY_DTR1:
                answer(_dtr1);
                break;
            case QUERY_DTR2:
                answer(_dtr2);
                break;
            case QUERY_DEVICE_TYPE:
                _nextDeviceTypeIndex = 0;
                if (_deviceTypeCount == 0)
                    answer(0);
                else if (_deviceTypeCount == 1)
                    answer(_deviceTypes[0]->type());
                else
                    answer(0xFF); // MASK: more than one, use QUERY NEXT DEVICE TYPE
                break;
            case QUERY_NEXT_DEVTYPE:
                if (_deviceTypeCount > 1 && _nextDeviceTypeIndex < _deviceTypeCount)
                    answer(_deviceTypes[_nextDeviceTypeIndex++]->type());
                else
                    answer(254); // no further device type
                break;
            case QUERY_PHYS_MIN:
                answer(_physicalMinLevel);
                break;
            case QUERY_ACTUAL_LEVEL:
                answer(_actualLevel);
                break;
            case QUERY_MAX_LEVEL:
                answer(_maxLevel);
                break;
            case QUERY_MIN_LEVEL:
                answer(_minLevel);
                break;
            case QUERY_POWER_ON_LEVEL:
                answer(_powerOnLevel);
                break;
            case QUERY_FAIL_LEVEL:
                answer(_systemFailureLevel);
                break;
            case QUERY_FADE_SPEEDS:
                answer((uint8_t)((_fadeTime << 4) | _fadeRate));
                break;
            case QUERY_EXT_FADE_TIME:
                answer(_extendedFadeTime);
                break;
            case QUERY_GROUPS_0_7:
                answer(_groups & 0xFF);
                break;
            case QUERY_GROUPS_8_15:
                answer(_groups >> 8);
                break;
            case QUERY_ADDRH:
                answer((_longAddress >> 16) & 0xFF);
                break;
            case QUERY_ADDRM:
                answer((_longAddress >> 8) & 0xFF);
                break;
            case QUERY_ADDRL:
                answer(_longAddress & 0xFF);
                break;

            default:
                // TODO: fading (UP, DOWN, using fade time/rate), GO TO LAST, IDENTIFY, failure states
                break;
        }
    }

    void Slave::handleExtendedCommand(const Frame &frame, uint8_t command, uint8_t enabledDeviceType)
    {
        // Application extended commands are only valid directly after ENABLE DEVICE TYPE
        if (enabledDeviceType == DEVICE_TYPE_NONE) return;

        DeviceTypes::Base *deviceType = findDeviceType(enabledDeviceType);
        if (!deviceType) return;

        if (deviceType->isConfigCommand(command) && !confirmRepeated(frame, enabledDeviceType))
        {
            // First frame of a send-twice command: the pair counts as one command, ENABLE DEVICE TYPE
            // stays valid for the repetition. Valid sequence: EDT, cmd, cmd (IEC 62386-209 11.3.4.2).
            _enabledDeviceType = enabledDeviceType;
            return;
        }

        DeviceTypes::Answer response;
        deviceType->handleCommand(*this, command, response);
        if (response.send) answer(response.value);
    }

    void Slave::readMemoryLocation()
    {
        // IEC 62386-102 9.10.5, 11.5.34: discarded if the bank is not implemented
        MemoryBanks::Base *bank = memoryBank(_dtr1);
        if (!bank) return;

        // reading any location releases the multi-byte latch of the other banks (9.10.5.2)
        if (bank != &_bank0) _bank0.releaseReadLatch();
        for (uint8_t i = 0; i < _memoryBankCount; i++)
            if (_memoryBanks[i] != bank) _memoryBanks[i]->releaseReadLatch();

        uint8_t value;
        const bool implemented = bank->read(_dtr0, value);
        // DTR0 is incremented below 0xFF, also for locations that are not implemented
        if (_dtr0 < 0xFF) _dtr0++;
        if (implemented) answer(value);
    }

    void Slave::writeMemoryLocation(uint8_t data, bool reply)
    {
        // IEC 62386-102 9.10.6, 11.7.17: discarded if write is not enabled or the bank is not implemented
        if (!_writeEnabled) return;
        MemoryBanks::Base *bank = memoryBank(_dtr1);
        if (!bank) return;

        const bool written = bank->write(_dtr0, data);
        if (_dtr0 < 0xFF) _dtr0++;
        if (written)
        {
            checkMemoryBankDirty(*bank);
            if (reply) answer(data);
        }
        // not written: answer NO (9.10.6.2)
    }

    void Slave::resetMemoryBanks()
    {
        // IEC 62386-102 11.4.5: DTR0 = 0: all implemented and unlocked banks except bank 0, else bank DTR0
        for (uint8_t i = 0; i < _memoryBankCount; i++)
        {
            MemoryBanks::Base &bank = *_memoryBanks[i];
            if (_dtr0 != 0 && bank.number() != _dtr0) continue;
            if (bank.reset())
            {
                checkMemoryBankDirty(bank);
                DALI_LOGI("Slave<%u>: memory bank %u reset", (unsigned)index(), (unsigned)bank.number());
            }
        }
    }

    void Slave::checkMemoryBankDirty(MemoryBanks::Base &bank)
    {
        if (!bank.dirty()) return;
        if (!_storage)
        {
            bank.clearDirty(); // nothing to save to
            return;
        }
        scheduleSave();
    }

    void Slave::scheduleSave()
    {
        _nvmPending = true;
        _nvmChangeTime = micros();
    }

    void Slave::checkDirty()
    {
        if (_nvmPending || !_storage) return;
        bool dirty = false;
        for (uint8_t i = 0; i < _memoryBankCount; i++) dirty |= _memoryBanks[i]->dirty();
        for (uint8_t i = 0; i < _deviceTypeCount; i++) dirty |= _deviceTypes[i]->dirty();
        if (dirty) scheduleSave();
    }

    void Slave::memoryBankKey(const MemoryBanks::Base &bank, char *key, size_t size) const
    {
        // e.g. "g0mb1": logical unit 0, memory bank 1 (max. 15 characters for NVS)
        // banks common for all logical units (e.g. 202): "mb202"
        if (bank.shared())
            snprintf(key, size, "mb%u", (unsigned)bank.number());
        else
            snprintf(key, size, "g%umb%u", (unsigned)_bank0.index(), (unsigned)bank.number());
    }

    void Slave::loadMemoryBanks()
    {
        if (!_storage) return;
        char key[Storage::Base::KEY_MAX_LENGTH + 1];
        for (uint8_t i = 0; i < _memoryBankCount; i++)
        {
            MemoryBanks::Base &bank = *_memoryBanks[i];
            if (!bank.persistentData() || bank.persistentSize() == 0) continue;
            memoryBankKey(bank, key, sizeof(key));
            // missing or invalid data: the bank keeps its factory values
            if (_storage->load(key, bank.persistentVersion(), bank.persistentData(), bank.persistentSize()))
            {
                bank.persistentLoaded();
                DALI_LOGI("Slave<%u>: memory bank %u loaded", (unsigned)index(), (unsigned)bank.number());
            }
            bank.clearDirty();
        }
    }

    void Slave::nvmVariableChanged()
    {
        if (!_storage) return; // nothing to save to
        _nvmVariablesDirty = true;
        scheduleSave();
    }

    void Slave::scenesKey(char *key, size_t size) const
    {
        // e.g. "g0scn": scene levels of logical unit 0
        snprintf(key, size, "g%uscn", (unsigned)_bank0.index());
    }

    void Slave::loadScenes()
    {
        if (!_storage) return;
        char key[Storage::Base::KEY_MAX_LENGTH + 1];
        scenesKey(key, sizeof(key));
        // every value is valid: 0-254 or MASK, limited to min/max level on GO TO SCENE
        if (_storage->load(key, SCENES_VERSION, _sceneLevels.data(), _sceneLevels.size()))
            DALI_LOGI("Slave<%u>: scenes loaded", (unsigned)index());
    }

    bool Slave::saveScenes()
    {
        char key[Storage::Base::KEY_MAX_LENGTH + 1];
        scenesKey(key, sizeof(key));
        return _storage->save(key, SCENES_VERSION, _sceneLevels.data(), _sceneLevels.size());
    }

    void Slave::deviceTypeKey(const DeviceTypes::Base &deviceType, char *key, size_t size) const
    {
        // e.g. "g0dt8": logical unit 0, device type 8
        snprintf(key, size, "g%udt%u", (unsigned)_bank0.index(), (unsigned)deviceType.type());
    }

    void Slave::loadDeviceTypes()
    {
        if (!_storage) return;
        char key[Storage::Base::KEY_MAX_LENGTH + 1];
        for (uint8_t i = 0; i < _deviceTypeCount; i++)
        {
            DeviceTypes::Base &deviceType = *_deviceTypes[i];
            if (!deviceType.persistentData() || deviceType.persistentSize() == 0) continue;
            deviceTypeKey(deviceType, key, sizeof(key));
            // missing or invalid data: the device type keeps its default values
            if (_storage->load(key, deviceType.persistentVersion(), deviceType.persistentData(), deviceType.persistentSize()))
            {
                deviceType.persistentLoaded();
                DALI_LOGI("Slave<%u>: device type %u loaded", (unsigned)index(), (unsigned)deviceType.type());
            }
            deviceType.clearDirty();
        }
    }

    void Slave::nvmKey(char *key, size_t size) const
    {
        // e.g. "g0nvm": NVM variables of logical unit 0
        snprintf(key, size, "g%unvm", (unsigned)_bank0.index());
    }

    bool Slave::loadNvmVariables()
    {
        if (!_storage) return false;
        char key[Storage::Base::KEY_MAX_LENGTH + 1];
        nvmKey(key, sizeof(key));
        // defaults for the variables that version 1 did not have
        uint8_t data[NVM_SIZE] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 254, 0, 7, 0};
        if (!_storage->load(key, NVM_VERSION, data, NVM_SIZE) && !_storage->load(key, 1, data, NVM_SIZE_V1))
            return false;

        uint8_t shortAddress = data[0];
        uint32_t longAddress = ((uint32_t)data[1] << 16) | ((uint32_t)data[2] << 8) | data[3];
        uint16_t groups = (uint16_t)((data[4] << 8) | data[5]);
        uint8_t powerOnLevel = data[6];
        uint8_t minLevel = data[7];
        uint8_t maxLevel = data[8];
        uint8_t fadeTime = data[10];
        uint8_t fadeRate = data[11];
        uint8_t extendedFadeTime = data[12];

        // CRC is fine, but the values must still make sense (e.g. other physical min level after a firmware update)
        bool valid = (shortAddress <= 63 || shortAddress == DALI_SHORT_ADDRESS_NONE) && minLevel >= _physicalMinLevel &&
                     minLevel <= maxLevel && maxLevel <= 254 && fadeTime <= 15 && fadeRate >= 1 && fadeRate <= 15 &&
                     extendedFadeTime <= 0x4F;
        if (!valid)
        {
            DALI_LOGE("Slave<%u>: NVM variables invalid, using defaults", (unsigned)index());
            return false;
        }

        _shortAddress = shortAddress;
        _longAddress = longAddress;
        _groups = groups;
        _powerOnLevel = powerOnLevel;
        _minLevel = minLevel;
        _maxLevel = maxLevel;
        _systemFailureLevel = data[9];
        _fadeTime = fadeTime;
        _fadeRate = fadeRate;
        _extendedFadeTime = extendedFadeTime;
        DALI_LOGI("Slave<%u>: NVM variables loaded", (unsigned)index());
        return true;
    }

    bool Slave::saveNvmVariables()
    {
        char key[Storage::Base::KEY_MAX_LENGTH + 1];
        nvmKey(key, sizeof(key));
        const uint8_t data[NVM_SIZE] = {
            _shortAddress,
            (uint8_t)(_longAddress >> 16),
            (uint8_t)(_longAddress >> 8),
            (uint8_t)_longAddress,
            (uint8_t)(_groups >> 8),
            (uint8_t)_groups,
            _powerOnLevel,
            _minLevel,
            _maxLevel,
            _systemFailureLevel,
            _fadeTime,
            _fadeRate,
            _extendedFadeTime,
        };
        return _storage->save(key, NVM_VERSION, data, sizeof(data));
    }

    void Slave::saveNonVolatile()
    {
        _nvmPending = false;
        if (!_storage) return;

        if (_nvmVariablesDirty)
        {
            if (saveNvmVariables())
            {
                _nvmVariablesDirty = false;
                DALI_LOGI("Slave<%u>: NVM variables saved", (unsigned)index());
            }
            else
            {
                scheduleSave(); // try again later
                DALI_LOGE("Slave<%u>: saving NVM variables failed", (unsigned)index());
            }
        }

        if (_scenesDirty)
        {
            if (saveScenes())
            {
                _scenesDirty = false;
                DALI_LOGI("Slave<%u>: scenes saved", (unsigned)index());
            }
            else
            {
                scheduleSave(); // try again later
                DALI_LOGE("Slave<%u>: saving scenes failed", (unsigned)index());
            }
        }

        char key[Storage::Base::KEY_MAX_LENGTH + 1];
        for (uint8_t i = 0; i < _deviceTypeCount; i++)
        {
            DeviceTypes::Base &deviceType = *_deviceTypes[i];
            if (!deviceType.dirty()) continue;
            if (!deviceType.persistentData() || deviceType.persistentSize() == 0)
            {
                deviceType.clearDirty(); // nothing to save
                continue;
            }
            deviceTypeKey(deviceType, key, sizeof(key));
            if (_storage->save(key, deviceType.persistentVersion(), deviceType.persistentData(), deviceType.persistentSize()))
            {
                deviceType.clearDirty();
                DALI_LOGI("Slave<%u>: device type %u saved", (unsigned)index(), (unsigned)deviceType.type());
            }
            else
            {
                scheduleSave(); // try again later
                DALI_LOGE("Slave<%u>: saving device type %u failed", (unsigned)index(), (unsigned)deviceType.type());
            }
        }

        for (uint8_t i = 0; i < _memoryBankCount; i++)
        {
            MemoryBanks::Base &bank = *_memoryBanks[i];
            if (!bank.dirty()) continue;
            memoryBankKey(bank, key, sizeof(key));
            if (_storage->save(key, bank.persistentVersion(), bank.persistentData(), bank.persistentSize()))
            {
                bank.clearDirty();
                DALI_LOGI("Slave<%u>: memory bank %u saved", (unsigned)index(), (unsigned)bank.number());
            }
            else
            {
                scheduleSave(); // try again later
                DALI_LOGE("Slave<%u>: saving memory bank %u failed", (unsigned)index(), (unsigned)bank.number());
            }
        }
    }

    void Slave::flush()
    {
        checkDirty();
        if (_nvmPending) saveNonVolatile();
    }

    bool Slave::confirmRepeated(const Frame &frame, uint8_t deviceType)
    {
        if (_repeatPending && _repeatData == frame.data && _repeatDeviceType == deviceType &&
            (frame.timestamp - _repeatTime) <= REPEAT_TIMEOUT_US)
        {
            _repeatPending = false;
            return true;
        }

        _repeatPending = true;
        _repeatData = frame.data;
        _repeatDeviceType = deviceType;
        _repeatTime = frame.timestamp;
        return false;
    }

    void Slave::answer(uint8_t value)
    {
        Frame frame;
        frame.data = value;
        frame.size = 8;
        frame.flags = DALI_FRAME_BACKWARD;
        _dll.transmitFrame(frame);
    }

    uint8_t Slave::limitLevel(uint8_t level) const
    {
        if (level == 0) return 0;
        if (level < _minLevel) return _minLevel;
        if (level > _maxLevel) return _maxLevel;
        return level;
    }

    void Slave::setLevel(uint8_t level)
    {
        if (level == _actualLevel) return;

        const uint8_t oldLevel = _actualLevel;
        _actualLevel = level;
        DALI_LOGI("Slave<%u>: level %u -> %u", (unsigned)index(), (unsigned)oldLevel, (unsigned)level);

        for (uint8_t i = 0; i < _deviceTypeCount; i++)
            _deviceTypes[i]->levelChanged(*this, oldLevel, level);
    }

    void Slave::goToScene(uint8_t scene)
    {
        // device types first: setLevel() does not call them if the level stays the same
        for (uint8_t i = 0; i < _deviceTypeCount; i++) _deviceTypes[i]->sceneRecalled(*this, scene);

        // MASK: not part of the scene, the level does not change (limitLevel() would give the max level)
        const uint8_t level = _sceneLevels[scene];
        if (level != SCENE_LEVEL_NONE) setLevel(limitLevel(level));
    }

    bool Slave::isAddressed(const Frame &frame) const
    {
        // Only 16 bit forward frames are for control gear
        // (8 bit = backward frame, 24 bit = control device).
        if (frame.size != 16) return false;

        const uint8_t address = (frame.data >> 8) & 0xFF;

        // 0AAAAAAS: short address 0-63
        if ((address & 0x80) == 0x00)
        {
            const uint8_t shortAddress = (address >> 1) & 0x3F;
            return _shortAddress != DALI_SHORT_ADDRESS_NONE && shortAddress == _shortAddress;
        }

        // 100GGGGS: group 0-15
        if ((address & 0xE0) == 0x80)
        {
            const uint8_t group = (address >> 1) & 0x0F;
            return (_groups >> group) & 0x01;
        }

        // 1111111S: broadcast
        if ((address & 0xFE) == 0xFE) return true;

        // 1111110S: broadcast unaddressed (DALI-2), only for slaves without short address
        if ((address & 0xFE) == 0xFC) return _shortAddress == DALI_SHORT_ADDRESS_NONE;

        // 101CCCC1, 110CCCC1: special commands (INITIALISE, RANDOMISE, DTR, ...), for all slaves
        if ((address & 0xE1) == 0xA1 || (address & 0xE1) == 0xC1) return true;

        // 111xxxxx (0xE0-0xFB): reserved
        return false;
    }
}; // namespace Dali
