#pragma once
#include <stddef.h>
#include "Dali/Platform.h"

namespace Dali
{
    namespace MemoryBanks
    {
        /**
         * One memory bank of a slave (IEC 62386-102 9.10).
         *
         * The base class implements everything that is equal for all banks (Table 9):
         * - 0x00: address of the last accessible location (ROM)
         * - 0x02: lock byte (RAM-RW, 0xFF after power on and RESET MEMORY BANK, never locked itself),
         *         except for bank 0 (hasLockByte() = false)
         * - 0xFF and locations above the last accessible one: not implemented (answer NO)
         * - latching of multi-byte values when their first byte (MSB) is read (9.10.5.2), see multiByteLength()
         * - latching of the complete bank with lock byte 0xAA (9.10.5.5), see bankLatchBuffer()
         * Derived classes implement location 0x01 and 0x03 up to the last accessible location.
         *
         * Not implemented yet: write buffer for multi-byte values (9.10.6.3), no bank needs it so far.
         */
        class Base
        {
            const uint8_t _number;
            const uint8_t _lastLocation;
            uint8_t _lockByte = LOCK_BYTE_LOCKED;
            bool _dirty = false;

            /** Multi-byte read latch (9.10.5.2). */
            static constexpr uint8_t READ_LATCH_SIZE = 8;
            uint8_t _readLatch[READ_LATCH_SIZE];
            uint8_t _readLatchValid = 0; // bit i: byte i implemented
            uint8_t _readLatchStart = 0;
            uint8_t _readLatchLength = 0;

            /** Complete bank latched with lock byte 0xAA (9.10.5.5). */
            bool _bankLatched = false;
            uint8_t _bankLatchValid[32]; // bit per location: implemented

            /** Location 0x01 or 0x03-lastLocation, from the bank latch if latched. */
            bool readContent(uint8_t location, uint8_t &value);
            void latchBank();

          protected:
            /**
             * Reads location 0x01 or 0x03-lastLocation.
             * Returns false if the location is not implemented (answer NO).
             * A location that is not implemented but allows MASK returns true with value 0xFF (9.10.5.3).
             */
            virtual bool readLocation(uint8_t location, uint8_t &value) = 0;

            /**
             * Writes location 0x01 or 0x03-lastLocation. locked: the lock byte is not 0x55.
             * Returns false if the location cannot be written (not implemented, ROM, locked, value out of
             * range, 9.10.6.2), then nothing must be changed. Call markDirty() if a non-volatile value changed.
             */
            virtual bool writeLocation(uint8_t location, uint8_t value, bool locked) { return false; }

            /** Sets all locations to their reset values (RESET MEMORY BANK). The lock byte is handled by the base. */
            virtual void resetLocations() {}

            /** false for bank 0: location 0x02 is not a lock byte there, the bank is read-only. */
            virtual bool hasLockByte() const { return true; }

            /**
             * Multi-byte values (9.10.5.2): number of bytes (2-8) of the value whose first byte (MSB) is at location,
             * 0 or 1 for single bytes. Reading the MSB latches all bytes of the value until a byte outside of it is read.
             */
            virtual uint8_t multiByteLength(uint8_t location) const { return 0; }

            /**
             * Buffer of lastLocation() + 1 bytes if the bank can be latched completely with lock byte 0xAA
             * (9.10.5.5, only if the memory bank table says so), nullptr otherwise.
             */
            virtual uint8_t *bankLatchBuffer() { return nullptr; }

            /** A non-volatile value changed and has to be saved. */
            void markDirty() { _dirty = true; }

          public:
            static constexpr uint8_t LOCK_BYTE_LOCKED = 0xFF;
            static constexpr uint8_t LOCK_BYTE_UNLOCKED = 0x55;
            static constexpr uint8_t LOCK_BYTE_LATCH = 0xAA;
            static constexpr uint8_t LOCATION_LAST = 0x00;
            static constexpr uint8_t LOCATION_LOCK = 0x02;
            static constexpr uint8_t LOCATION_RESERVED = 0xFF;
            /** Value of a byte that is temporarily unavailable (9.10.5.4), in multi-byte values for all bytes but the LSB. */
            static constexpr uint8_t TMASK = 0xFE;
            static constexpr uint8_t MASK = 0xFF;

            /** number: 0-255, lastLocation: 0x03-0xFE. */
            Base(uint8_t number, uint8_t lastLocation);
            virtual ~Base() = default;

            uint8_t number() const { return _number; }
            uint8_t lastLocation() const { return _lastLocation; }
            uint8_t lockByte() const { return _lockByte; }
            /** Lockable locations are read-only while the lock byte is not 0x55. */
            bool locked() const { return !hasLockByte() || _lockByte != LOCK_BYTE_UNLOCKED; }
            /** The complete bank is latched (lock byte 0xAA). */
            bool bankLatched() const { return _bankLatched; }

            /** READ MEMORY LOCATION. false: answer NO. */
            bool read(uint8_t location, uint8_t &value);
            /** WRITE MEMORY LOCATION. true: written (answer data), false: answer NO, nothing written. */
            bool write(uint8_t location, uint8_t value);
            /** RESET MEMORY BANK: resets an unlocked bank and locks it. false if the bank is locked. */
            bool reset();
            /** Power on: lock byte 0xFF, no latches. Called by Slave::init(). */
            virtual void powerOn();
            /** Ends the multi-byte read latch, e.g. when a location of another bank is read. */
            void releaseReadLatch() { _readLatchLength = 0; }

            /**
             * true if the bank is common for all logical units of the bus unit (e.g. 202): the same object is
             * attached to all slaves and stored only once (key without the index of the slave).
             */
            virtual bool shared() const { return false; }

            /**
             * Non-volatile content to persist, nullptr if the bank has none.
             * Loaded by the slave on init(), saved some time after a change (dirty()).
             */
            virtual uint8_t *persistentData() { return nullptr; }
            virtual size_t persistentSize() const { return 0; }
            /** Layout version of the persistent data. Increment it when the layout changes, old data is then discarded. */
            virtual uint8_t persistentVersion() const { return 1; }
            /** Called after persistentData() was loaded from the storage. */
            virtual void persistentLoaded() {}

            bool dirty() const { return _dirty; }
            void clearDirty() { _dirty = false; }
        };
    } // namespace MemoryBanks
} // namespace Dali
