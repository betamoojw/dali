#pragma once
#include "Dali/DeviceTypes/Base.h"
#include "Dali/MemoryBanks/Bank202.h"
#include "Dali/Mutex.h"

#ifndef DALI_ENERGY_SAVE_INTERVAL_US
/** The energy is saved at most this often (IEC 62386-102 9.17: within 30 s), only if the shown value changed. */
#define DALI_ENERGY_SAVE_INTERVAL_US 30000000UL
#endif

namespace Dali
{
    namespace DeviceTypes
    {
        /**
         * Device type 51: energy reporting (IEC 62386-252), memory bank 202 (active energy and power).
         * No output and no own commands except QUERY EXTENDED VERSION NUMBER.
         *
         * Attach one object to all slaves of the bus unit (bank 202 is common for all logical units).
         * The application reports the measured power with setActivePower() (any task); the energy is
         * integrated there (so every change, e.g. while dimming, is accounted) and in process() for the time
         * since the last value. The bank is only updated in process(), i.e. in the DALI task.
         */
        class Dt51Energy : public Base
        {
            MemoryBanks::Bank202 _bank;
            Mutex _mutex;
            // protected by _mutex
            bool _powerValid = false;
            uint32_t _powerMw = 0;
            unsigned long _lastTime = 0;
            uint64_t _pendingNj = 0;
            // DALI task only
            uint64_t _savedEnergy = 0;
            unsigned long _lastSaveTime = 0;
            bool _saveTimeStarted = false;

            /** Adds the energy of the current power up to now. _mutex must be locked. */
            void integrate(unsigned long now);

          public:
            static constexpr uint8_t DEVICE_TYPE = 51;
            /** Extended version number 2.0 (IEC 62386-252 Table 4). */
            static constexpr uint8_t EXTENDED_VERSION = 0x08;

            /** energyScale: unit of the energy 10^x Wh, powerScale: unit of the power 10^x W (-6..+6). */
            explicit Dt51Energy(int8_t energyScale = 0, int8_t powerScale = 0) : _bank(energyScale, powerScale) {}

            uint8_t type() const override { return DEVICE_TYPE; }
            void init(Slave &slave) override;
            void process(Slave &slave) override;
            void handleCommand(Slave &slave, uint8_t opcode, Answer &answer) override;

            /** Measured active input power in mW. Can be called from any task. */
            void setActivePower(uint32_t milliwatt);
            /** The power is unknown (e.g. measurement not ready): bank shows TMASK, no energy is added. */
            void powerUnavailable();

            MemoryBanks::Bank202 &bank() { return _bank; }
        };
    } // namespace DeviceTypes
} // namespace Dali
