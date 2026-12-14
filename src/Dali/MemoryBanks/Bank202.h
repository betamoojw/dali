#pragma once
#include "Dali/MemoryBanks/Base.h"

namespace Dali
{
    namespace MemoryBanks
    {
        /**
         * Memory bank 202, active energy and power (IEC 62386-252 9.2.6, Table 1), device type 51.
         * Common for all logical units: attach the same object to all slaves (done by DeviceTypes::Dt51Energy).
         *
         * 0x03 version 0x01, 0x04 scale of the energy (10^x Wh), 0x05-0x0A ActiveEnergy (48 bit, NVM-RO),
         * 0x0B scale of the power (10^x W), 0x0C-0x0F ActivePower (32 bit, RAM-RO, TMASK until the first value).
         * Multi-byte values are latched when their MSB is read, the bank can be latched with lock byte 0xAA.
         * The energy is kept internally in nJ and persisted; counters stop at MASK - 2 (9.2.5).
         */
        class Bank202 : public Base
        {
            const int8_t _energyScale;
            const int8_t _powerScale;
            uint64_t _energyNj = 0;
            uint32_t _power = 0;
            bool _powerValid = false;
            uint8_t _bankLatch[0x10];
            uint8_t _persist[8];

          protected:
            bool readLocation(uint8_t location, uint8_t &value) override;
            uint8_t multiByteLength(uint8_t location) const override;
            uint8_t *bankLatchBuffer() override { return _bankLatch; }

          public:
            static constexpr uint8_t NUMBER = 202;
            static constexpr uint64_t ENERGY_MAX = 0xFFFFFFFFFFFDULL; // MASK - 2
            static constexpr uint32_t POWER_MAX = 0xFFFFFFFDUL;       // MASK - 2

            /** energyScale: unit of ActiveEnergy as 10^x Wh, powerScale: unit of ActivePower as 10^x W, both -6..+6. */
            Bank202(int8_t energyScale = 0, int8_t powerScale = 0);

            bool shared() const override { return true; }

            /** Adds energy in nJ (= mW * us). */
            void addEnergy(uint64_t nanojoule);
            /** Total energy in nJ. */
            uint64_t energyNanojoule() const { return _energyNj; }
            /** ActiveEnergy as shown in the bank (unit 10^energyScale Wh, rounded, max. ENERGY_MAX). */
            uint64_t energy() const;
            /** Sets ActivePower from mW (shown rounded in 10^powerScale W). */
            void setPower(uint32_t milliwatt);
            /** ActivePower is temporarily unavailable (TMASK). */
            void powerUnavailable() { _powerValid = false; }
            /** ActivePower as shown in the bank, POWER_MAX + 1 (TMASK) if unavailable. */
            uint32_t power() const { return _powerValid ? _power : POWER_MAX + 1; }

            /** Requests saving the energy (deferred by the slave). */
            void requestSave() { markDirty(); }

            uint8_t *persistentData() override;
            size_t persistentSize() const override { return sizeof(_persist); }
            void persistentLoaded() override;
        };
    } // namespace MemoryBanks
} // namespace Dali
