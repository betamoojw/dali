#pragma once
#include "Dali/MemoryBanks/Base.h"

namespace Dali
{
    namespace MemoryBanks
    {
        /**
         * Memory bank 1, optional, luminaire information (IEC 62386-102 9.10.8, Table 11, extended by DiiA Part 251).
         *
         * - 0x00: last accessible location 0x77 (allowed range [0x77, 0xFE])
         * - 0x01: indicator byte, not implemented (answer NO)
         * - 0x02: lock byte (handled by Base)
         * - 0x03-0x08: luminaire manufacturer GTIN
         * - 0x09-0x10: luminaire identification number
         * - 0x11-0x12: content format ID (factory 0x0003)
         * - 0x13: year of manufacture, 0x14: week of manufacture
         * - 0x15-0x16: nominal input power [W], 0x17-0x18: power at minimum dim level [W]
         * - 0x19-0x1A: nominal minimum AC mains voltage [V], 0x1B-0x1C: nominal maximum AC mains voltage [V]
         * - 0x1D-0x1F: nominal light output [lm], 0x20: CRI
         * - 0x21-0x77: further luminaire data, stored as plain bytes (setByte()/byte())
         *
         * All data locations are NVM-RW, lockable, factory value 0xFF (except the content format ID), and
         * RESET MEMORY BANK does not change them (it only locks the bank). Multi-byte values are MSB first.
         *
         * The setters are meant for the application (e.g. on first start): they ignore the lock byte, mark the
         * bank dirty if a value changed and it is then persisted by the storage of the slave.
         * The value MASK (all bits set) means "unknown".
         *
         * Attach it with Slave::addMemoryBank().
         */
        class Bank1 : public Base
        {
          public:
            static constexpr uint8_t LAST_LOCATION = 0x77;
            static constexpr uint8_t FIRST_DATA_LOCATION = 0x03;
            static constexpr size_t DATA_SIZE = LAST_LOCATION - FIRST_DATA_LOCATION + 1;

            static constexpr uint8_t LOCATION_GTIN = 0x03;               // 6 bytes
            static constexpr uint8_t LOCATION_ID = 0x09;                 // 8 bytes
            static constexpr uint8_t LOCATION_CONTENT_FORMAT_ID = 0x11;  // 2 bytes
            static constexpr uint8_t LOCATION_YEAR = 0x13;               // 1 byte
            static constexpr uint8_t LOCATION_WEEK = 0x14;               // 1 byte
            static constexpr uint8_t LOCATION_INPUT_POWER = 0x15;        // 2 bytes
            static constexpr uint8_t LOCATION_MIN_DIM_POWER = 0x17;      // 2 bytes
            static constexpr uint8_t LOCATION_MIN_MAINS_VOLTAGE = 0x19;  // 2 bytes
            static constexpr uint8_t LOCATION_MAX_MAINS_VOLTAGE = 0x1B;  // 2 bytes
            static constexpr uint8_t LOCATION_LIGHT_OUTPUT = 0x1D;       // 3 bytes
            static constexpr uint8_t LOCATION_CRI = 0x20;                // 1 byte

            static constexpr uint16_t CONTENT_FORMAT_ID_DEFAULT = 0x0003;
            static constexpr uint8_t UNKNOWN_8 = 0xFF;
            static constexpr uint16_t UNKNOWN_16 = 0xFFFF;
            static constexpr uint32_t UNKNOWN_24 = 0xFFFFFF;

          private:
            uint8_t _data[DATA_SIZE];

            /** Writes count bytes (1-8) MSB first, marks dirty on change. */
            void setValue(uint8_t location, uint8_t count, uint64_t value);
            /** Reads count bytes (1-8) MSB first. */
            uint64_t value(uint8_t location, uint8_t count) const;

          protected:
            bool readLocation(uint8_t location, uint8_t &value) override;
            bool writeLocation(uint8_t location, uint8_t value, bool locked) override;

          public:
            Bank1();

            uint8_t *persistentData() override { return _data; }
            size_t persistentSize() const override { return DATA_SIZE; }
            uint8_t persistentVersion() const override { return 2; }

            /** Raw access to one data location 0x03-LAST_LOCATION. Others are ignored / give 0xFF. */
            void setByte(uint8_t location, uint8_t value);
            uint8_t byte(uint8_t location) const;

            /** Luminaire manufacturer GTIN (48 bit), 0x03-0x08. */
            void setLuminaireGtin(uint64_t gtin) { setValue(LOCATION_GTIN, 6, gtin); }
            uint64_t luminaireGtin() const { return value(LOCATION_GTIN, 6); }
            /** Luminaire GTIN, MSB first. */
            void oemGtin(uint8_t gtin[6]) const;

            /** Luminaire identification number (64 bit), 0x09-0x10. */
            void setLuminaireId(uint64_t id) { setValue(LOCATION_ID, 8, id); }
            uint64_t luminaireId() const { return value(LOCATION_ID, 8); }
            /** Luminaire identification number, LSB in id[7]. */
            void oemId(uint8_t id[8]) const;

            /** Content format ID, 0x11-0x12, factory 0x0003. */
            void setContentFormatId(uint16_t id) { setValue(LOCATION_CONTENT_FORMAT_ID, 2, id); }
            uint16_t contentFormatId() const { return value(LOCATION_CONTENT_FORMAT_ID, 2); }

            /** Year of manufacture, 0x13: [0, 99] = YY, [100, 0xFF] = unknown. */
            void setYearOfManufacture(uint8_t yy) { setValue(LOCATION_YEAR, 1, yy); }
            uint8_t yearOfManufacture() const { return value(LOCATION_YEAR, 1); }

            /** Week of manufacture, 0x14: [1, 53] = WW, 0 and [54, 0xFF] = unknown. */
            void setWeekOfManufacture(uint8_t ww) { setValue(LOCATION_WEEK, 1, ww); }
            uint8_t weekOfManufacture() const { return value(LOCATION_WEEK, 1); }

            /** Year and week of manufacture in one call. */
            void setDateOfManufacture(uint8_t yy, uint8_t ww)
            {
                setYearOfManufacture(yy);
                setWeekOfManufacture(ww);
            }

            /** Nominal input power [W], 0x15-0x16: [0, 0xFFFE] = power, 0xFFFF = unknown. */
            void setNominalInputPower(uint16_t watt) { setValue(LOCATION_INPUT_POWER, 2, watt); }
            uint16_t nominalInputPower() const { return value(LOCATION_INPUT_POWER, 2); }

            /** Power at minimum dim level [W], 0x17-0x18: [0, 0xFFFE] = power, 0xFFFF = unknown. */
            void setPowerAtMinimumDimLevel(uint16_t watt) { setValue(LOCATION_MIN_DIM_POWER, 2, watt); }
            uint16_t powerAtMinimumDimLevel() const { return value(LOCATION_MIN_DIM_POWER, 2); }

            /** Nominal minimum AC mains voltage [V], 0x19-0x1A: [90, 480] = voltage, others = unknown. */
            void setNominalMinimumMainsVoltage(uint16_t volt) { setValue(LOCATION_MIN_MAINS_VOLTAGE, 2, volt); }
            uint16_t nominalMinimumMainsVoltage() const { return value(LOCATION_MIN_MAINS_VOLTAGE, 2); }

            /** Nominal maximum AC mains voltage [V], 0x1B-0x1C: [90, 480] = voltage, others = unknown. */
            void setNominalMaximumMainsVoltage(uint16_t volt) { setValue(LOCATION_MAX_MAINS_VOLTAGE, 2, volt); }
            uint16_t nominalMaximumMainsVoltage() const { return value(LOCATION_MAX_MAINS_VOLTAGE, 2); }

            /** Nominal minimum and maximum AC mains voltage in one call. */
            void setNominalMainsVoltage(uint16_t minVolt, uint16_t maxVolt)
            {
                setNominalMinimumMainsVoltage(minVolt);
                setNominalMaximumMainsVoltage(maxVolt);
            }

            /** Nominal light output [lm], 0x1D-0x1F (24 bit): [0, 0xFFFFFE] = light output, 0xFFFFFF = unknown. */
            void setNominalLightOutput(uint32_t lumen) { setValue(LOCATION_LIGHT_OUTPUT, 3, lumen & UNKNOWN_24); }
            uint32_t nominalLightOutput() const { return value(LOCATION_LIGHT_OUTPUT, 3); }

            /** Colour rendering index, 0x20: [0, 100] = CRI, [101, 0xFF] = unknown. */
            void setCri(uint8_t cri) { setValue(LOCATION_CRI, 1, cri); }
            uint8_t cri() const { return value(LOCATION_CRI, 1); }
        };
    } // namespace MemoryBanks
} // namespace Dali
