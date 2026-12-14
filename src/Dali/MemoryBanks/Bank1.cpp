#include "Bank1.h"
#include <string.h>

namespace Dali
{
    namespace MemoryBanks
    {
        Bank1::Bank1() : Base(1, LAST_LOCATION)
        {
            memset(_data, 0xFF, sizeof(_data)); // factory default
            _data[LOCATION_CONTENT_FORMAT_ID - FIRST_DATA_LOCATION] = CONTENT_FORMAT_ID_DEFAULT >> 8;
            _data[LOCATION_CONTENT_FORMAT_ID + 1 - FIRST_DATA_LOCATION] = CONTENT_FORMAT_ID_DEFAULT & 0xFF;
        }

        bool Bank1::readLocation(uint8_t location, uint8_t &value)
        {
            if (location < FIRST_DATA_LOCATION) return false; // 0x01 indicator byte: not implemented
            value = _data[location - FIRST_DATA_LOCATION];
            return true;
        }

        bool Bank1::writeLocation(uint8_t location, uint8_t value, bool locked)
        {
            if (location < FIRST_DATA_LOCATION) return false;
            if (locked) return false; // all data locations are lockable

            setByte(location, value);
            return true;
        }

        void Bank1::setByte(uint8_t location, uint8_t value)
        {
            if (location < FIRST_DATA_LOCATION || location > LAST_LOCATION) return;

            uint8_t &target = _data[location - FIRST_DATA_LOCATION];
            if (target != value)
            {
                target = value;
                markDirty();
            }
        }

        uint8_t Bank1::byte(uint8_t location) const
        {
            if (location < FIRST_DATA_LOCATION || location > LAST_LOCATION) return 0xFF;
            return _data[location - FIRST_DATA_LOCATION];
        }

        void Bank1::setValue(uint8_t location, uint8_t count, uint64_t value)
        {
            for (int i = count - 1; i >= 0; i--)
            {
                setByte(location + i, value & 0xFF);
                value >>= 8;
            }
        }

        uint64_t Bank1::value(uint8_t location, uint8_t count) const
        {
            uint64_t result = 0;
            for (uint8_t i = 0; i < count; i++) result = (result << 8) | byte(location + i);
            return result;
        }

        void Bank1::oemGtin(uint8_t gtin[6]) const
        {
            memcpy(gtin, &_data[LOCATION_GTIN - FIRST_DATA_LOCATION], 6);
        }

        void Bank1::oemId(uint8_t id[8]) const
        {
            memcpy(id, &_data[LOCATION_ID - FIRST_DATA_LOCATION], 8);
        }
    } // namespace MemoryBanks
} // namespace Dali
