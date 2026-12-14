#include "Bank202.h"

namespace Dali
{
    namespace MemoryBanks
    {
        static int8_t clampScale(int8_t scale) { return scale < -6 ? -6 : (scale > 6 ? 6 : scale); }

        static uint64_t pow10(uint8_t exponent)
        {
            uint64_t value = 1;
            while (exponent--) value *= 10;
            return value;
        }

        /** a / b rounded to the nearest integer, 0.5 rounded up (IEC 62386-252 9.2.3). */
        static uint64_t divRound(uint64_t a, uint64_t b) { return a / b + ((a % b) * 2 >= b ? 1 : 0); }

        Bank202::Bank202(int8_t energyScale, int8_t powerScale)
            : Base(NUMBER, 0x0F), _energyScale(clampScale(energyScale)), _powerScale(clampScale(powerScale))
        {
        }

        void Bank202::addEnergy(uint64_t nanojoule)
        {
            if (_energyNj > UINT64_MAX - nanojoule)
                _energyNj = UINT64_MAX;
            else
                _energyNj += nanojoule;
        }

        uint64_t Bank202::energy() const
        {
            // 1 Wh = 3.6e12 nJ; unit = 10^scale Wh
            uint64_t value;
            if (_energyScale >= 0)
                value = divRound(divRound(_energyNj, 3600000000000ULL), pow10(_energyScale));
            else
                value = divRound(_energyNj, 3600000000000ULL / pow10(-_energyScale));
            return value > ENERGY_MAX ? ENERGY_MAX : value;
        }

        void Bank202::setPower(uint32_t milliwatt)
        {
            // unit = 10^scale W = 10^(scale + 3) mW
            const int exponent = _powerScale + 3;
            uint64_t value;
            if (exponent >= 0)
                value = divRound(milliwatt, pow10(exponent));
            else
                value = (uint64_t)milliwatt * pow10(-exponent);
            _power = value > POWER_MAX ? POWER_MAX : (uint32_t)value;
            _powerValid = true;
        }

        uint8_t Bank202::multiByteLength(uint8_t location) const
        {
            if (location == 0x05) return 6; // ActiveEnergy
            if (location == 0x0C) return 4; // ActivePower
            return 0;
        }

        bool Bank202::readLocation(uint8_t location, uint8_t &value)
        {
            if (location >= 0x05 && location <= 0x0A)
            {
                value = (energy() >> (8 * (0x0A - location))) & 0xFF;
                return true;
            }
            if (location >= 0x0C && location <= 0x0F)
            {
                value = (power() >> (8 * (0x0F - location))) & 0xFF;
                return true;
            }
            switch (location)
            {
                case 0x03: value = 0x01; return true; // version of the memory bank
                case 0x04: value = (uint8_t)_energyScale; return true;
                case 0x0B: value = (uint8_t)_powerScale; return true;
                default: return false; // 0x01 indicator byte: not implemented
            }
        }

        uint8_t *Bank202::persistentData()
        {
            for (int i = 0; i < 8; i++) _persist[i] = (_energyNj >> (8 * i)) & 0xFF;
            return _persist;
        }

        void Bank202::persistentLoaded()
        {
            _energyNj = 0;
            for (int i = 0; i < 8; i++) _energyNj |= (uint64_t)_persist[i] << (8 * i);
        }
    } // namespace MemoryBanks
} // namespace Dali
