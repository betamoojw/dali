#include "Base.h"
#include <string.h>

namespace Dali
{
    namespace MemoryBanks
    {
        Base::Base(uint8_t number, uint8_t lastLocation)
            : _number(number), _lastLocation(lastLocation < 0x03 ? 0x03 : (lastLocation > 0xFE ? 0xFE : lastLocation))
        {
        }

        void Base::powerOn()
        {
            _lockByte = LOCK_BYTE_LOCKED;
            _bankLatched = false;
            releaseReadLatch();
        }

        bool Base::readContent(uint8_t location, uint8_t &value)
        {
            if (!_bankLatched) return readLocation(location, value);
            value = bankLatchBuffer()[location];
            return (_bankLatchValid[location >> 3] >> (location & 7)) & 1;
        }

        void Base::latchBank()
        {
            uint8_t *buffer = bankLatchBuffer();
            memset(_bankLatchValid, 0, sizeof(_bankLatchValid));
            for (unsigned location = 0x01; location <= _lastLocation; location++)
            {
                if (location == LOCATION_LOCK) continue;
                buffer[location] = 0;
                if (readLocation(location, buffer[location]))
                    _bankLatchValid[location >> 3] |= 1 << (location & 7);
            }
            _bankLatched = true;
        }

        bool Base::read(uint8_t location, uint8_t &value)
        {
            if (location == LOCATION_RESERVED || location > _lastLocation)
            {
                releaseReadLatch();
                return false;
            }

            if (location == LOCATION_LAST)
            {
                releaseReadLatch();
                value = _lastLocation;
                return true;
            }
            if (location == LOCATION_LOCK && hasLockByte())
            {
                releaseReadLatch();
                value = _lockByte;
                return true;
            }

            // further byte of the latched multi-byte value
            if (_readLatchLength > 1 && location > _readLatchStart && location < _readLatchStart + _readLatchLength)
            {
                const uint8_t i = location - _readLatchStart;
                value = _readLatch[i];
                return (_readLatchValid >> i) & 1;
            }
            releaseReadLatch();

            // first byte of a multi-byte value: latch all bytes (9.10.5.2)
            uint8_t length = multiByteLength(location);
            if (length > 1)
            {
                if (length > READ_LATCH_SIZE) length = READ_LATCH_SIZE;
                if (location + length - 1 > _lastLocation) length = _lastLocation - location + 1;
                _readLatchValid = 0;
                for (uint8_t i = 0; i < length; i++)
                {
                    _readLatch[i] = 0;
                    if (readContent(location + i, _readLatch[i])) _readLatchValid |= 1 << i;
                }
                _readLatchStart = location;
                _readLatchLength = length;
                value = _readLatch[0];
                return _readLatchValid & 1;
            }

            return readContent(location, value);
        }

        bool Base::write(uint8_t location, uint8_t value)
        {
            if (location == LOCATION_RESERVED || location > _lastLocation) return false;

            if (location == LOCATION_LAST) return false; // ROM

            if (location == LOCATION_LOCK && hasLockByte())
            {
                // the lock byte itself is never locked (9.10.2)
                if (bankLatchBuffer())
                {
                    // 0xAA latches (or re-latches) the complete bank, other values remove the latch (9.10.5.5)
                    if (value == LOCK_BYTE_LATCH)
                        latchBank();
                    else
                        _bankLatched = false;
                    releaseReadLatch();
                }
                _lockByte = value;
                return true;
            }

            // a latched bank behaves as if the location were not implemented (9.10.5.5)
            if (_bankLatched) return false;

            return writeLocation(location, value, locked());
        }

        bool Base::reset()
        {
            // a bank has to be unlocked to reset lockable and non-lockable locations (11.4.5)
            if (locked()) return false;
            resetLocations();
            _lockByte = LOCK_BYTE_LOCKED; // followed by locking the bank (9.11.2)
            _bankLatched = false;
            releaseReadLatch();
            return true;
        }
    } // namespace MemoryBanks
} // namespace Dali
