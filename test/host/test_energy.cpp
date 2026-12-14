#include "DaliBus.h"
#include "RecordingOutput.h"
#include "Dali/DeviceTypes/Dt51Energy.h"
#include "Dali/DeviceTypes/Dt6Led.h"
#include "Dali/Storage/Ram.h"

using namespace Dali;

/** Device type 51, energy reporting (IEC 62386-252), memory bank 202. */
class Energy : public DaliBus
{
  protected:
    static constexpr unsigned long SECOND = 1000000UL;
    static constexpr uint64_t WH_NJ = 3600000000000ULL; // 1 Wh in nJ

    Storage::Ram storage;

    Slave &addEnergySlave(DeviceTypes::Dt51Energy &energy, uint8_t index = 0)
    {
        return addSlaveWith([&, index](Slave &slave) {
            slave.storage(storage);
            slave.addDeviceType(energy);
            BusUnitInfo *info = new BusUnitInfo(); // leaks in tests only
            info->controlGearUnits = 2;
            slave.busUnit(*info, index);
        });
    }

    void processAll()
    {
        for (auto &s : slaves) s->process();
    }

    Answer read() { return query(broadcast(), READ_MEMORY_LOCATION); }
    void select(uint8_t bank, uint8_t location)
    {
        setDtr1(bank);
        setDtr0(location);
    }
    uint64_t readValue(uint8_t location, uint8_t length)
    {
        select(202, location);
        uint64_t value = 0;
        for (uint8_t i = 0; i < length; i++)
        {
            Answer a = read();
            EXPECT_EQ(a.kind, Answer::Value);
            value = (value << 8) | a.value;
        }
        return value;
    }
    uint64_t readEnergy() { return readValue(0x05, 6); }
    uint64_t readPower() { return readValue(0x0C, 4); }
    void writeLock(uint8_t value)
    {
        select(202, 0x02);
        command(broadcast(), ENABLE_WRITE_MEMORY);
        EXPECT_EQ(querySpecial(SpecialCommand::WRITE_MEMORY_LOCATION, value), Answer::of(value));
    }
};

TEST_F(Energy, DeviceTypeAndVersion)
{
    DeviceTypes::Dt51Energy energy;
    addEnergySlave(energy);
    EXPECT_EQ(query(broadcast(), QUERY_DEVICE_TYPE), Answer::of(51));
    EXPECT_EQ(queryExtended(broadcast(), 51, 255), Answer::of(0x08));
}

TEST_F(Energy, DeviceTypeNextToDt6)
{
    RecordingOutput output;
    DeviceTypes::Dt6Led led(output);
    DeviceTypes::Dt51Energy energy;
    addSlave({&energy, &led});
    EXPECT_EQ(query(broadcast(), QUERY_DEVICE_TYPE), Answer::of(0xFF));
    EXPECT_EQ(query(broadcast(), QUERY_NEXT_DEVTYPE), Answer::of(6));
    EXPECT_EQ(query(broadcast(), QUERY_NEXT_DEVTYPE), Answer::of(51));
}

TEST_F(Energy, BankHeader)
{
    DeviceTypes::Dt51Energy energy(-3, -1);
    addEnergySlave(energy);
    select(0, 0x02);
    EXPECT_EQ(read(), Answer::of(202)); // last accessible bank
    select(202, 0x00);
    EXPECT_EQ(read(), Answer::of(0x0F));
    EXPECT_EQ(read(), Answer::none());   // indicator byte
    EXPECT_EQ(read(), Answer::of(0xFF)); // lock byte
    EXPECT_EQ(read(), Answer::of(0x01)); // version
    EXPECT_EQ(read(), Answer::of(0xFD)); // energy scale -3 (mWh)
    select(202, 0x0B);
    EXPECT_EQ(read(), Answer::of(0xFF)); // power scale -1 (0.1 W)
}

TEST_F(Energy, PowerUnavailableUntilFirstValue)
{
    DeviceTypes::Dt51Energy energy;
    addEnergySlave(energy);
    processAll();
    EXPECT_EQ(readPower(), 0xFFFFFFFEu); // TMASK
}

TEST_F(Energy, PowerIsRounded)
{
    DeviceTypes::Dt51Energy energy(0, -1); // 0.1 W
    addEnergySlave(energy);
    energy.setActivePower(12345);          // 12.345 W
    processAll();
    EXPECT_EQ(readPower(), 123u);
    energy.setActivePower(12350);
    processAll();
    EXPECT_EQ(readPower(), 124u); // 0.5 rounded up
}

TEST_F(Energy, EnergyFollowsPowerChanges)
{
    DeviceTypes::Dt51Energy energy(-3, 0); // mWh
    addEnergySlave(energy);
    energy.setActivePower(3600); // 3.6 W = 1 mWh per second
    TestClock::advance(SECOND);
    energy.setActivePower(7200); // dimmed up after 1 s: 1 mWh so far
    TestClock::advance(SECOND / 2);
    energy.setActivePower(0); // off after 0.5 s: +1 mWh
    TestClock::advance(10 * SECOND);
    processAll();
    EXPECT_EQ(readEnergy(), 2u);
    EXPECT_EQ(readPower(), 0u);
}

TEST_F(Energy, EnergyGrowsWithConstantPower)
{
    DeviceTypes::Dt51Energy energy(-3, 0);
    addEnergySlave(energy);
    energy.setActivePower(3600);
    TestClock::advance(3 * SECOND);
    processAll();
    TestClock::advance(2 * SECOND);
    processAll();
    EXPECT_EQ(readEnergy(), 5u);
}

TEST_F(Energy, NoEnergyWhileUnavailable)
{
    DeviceTypes::Dt51Energy energy(-3, 0);
    addEnergySlave(energy);
    TestClock::advance(5 * SECOND);
    energy.setActivePower(3600);
    energy.powerUnavailable();
    TestClock::advance(5 * SECOND);
    processAll();
    EXPECT_EQ(readEnergy(), 0u);
}

TEST_F(Energy, CounterStopsAtMaximum)
{
    MemoryBanks::Bank202 bank(-6, -6); // uWh, uW
    bank.addEnergy(UINT64_MAX / 2);
    bank.addEnergy(UINT64_MAX / 2);
    bank.addEnergy(UINT64_MAX / 2);
    EXPECT_EQ(bank.energyNanojoule(), UINT64_MAX); // no overflow (9.2.5)
    EXPECT_LE(bank.energy(), MemoryBanks::Bank202::ENERGY_MAX);
    bank.setPower(0xFFFFFFFFu);
    EXPECT_EQ(bank.power(), MemoryBanks::Bank202::POWER_MAX);
}

TEST_F(Energy, MultiByteValueIsLatched)
{
    DeviceTypes::Dt51Energy energy(0, 0); // Wh
    addEnergySlave(energy);
    energy.bank().addEnergy(0x0102 * WH_NJ);

    select(202, 0x05);
    EXPECT_EQ(read(), Answer::of(0x00)); // MSB: latches the 6 bytes
    energy.bank().addEnergy(0x0101 * WH_NJ); // now 0x0203
    for (int i = 0; i < 3; i++) EXPECT_EQ(read(), Answer::of(0x00));
    EXPECT_EQ(read(), Answer::of(0x01));
    EXPECT_EQ(read(), Answer::of(0x02)); // old value
    EXPECT_EQ(readEnergy(), 0x0203u);    // MSB read again: new value
}

TEST_F(Energy, ReadingOtherLocationReleasesLatch)
{
    DeviceTypes::Dt51Energy energy(0, 0);
    addEnergySlave(energy);
    energy.bank().addEnergy(2 * WH_NJ);
    select(202, 0x05);
    read();                             // latch
    energy.bank().addEnergy(1 * WH_NJ); // 3
    select(202, 0x03);
    read(); // single byte value: latch released
    select(202, 0x0A);
    EXPECT_EQ(read(), Answer::of(3));
}

TEST_F(Energy, ReadingOtherBankReleasesLatch)
{
    DeviceTypes::Dt51Energy energy(0, 0);
    addEnergySlave(energy);
    energy.bank().addEnergy(2 * WH_NJ);
    select(202, 0x05);
    read();
    energy.bank().addEnergy(1 * WH_NJ);
    select(0, 0x03);
    read();
    select(202, 0x0A);
    EXPECT_EQ(read(), Answer::of(3));
}

TEST_F(Energy, BankLatchWithLockByte0xAA)
{
    DeviceTypes::Dt51Energy energy(0, 0);
    addEnergySlave(energy);
    energy.bank().addEnergy(2 * WH_NJ);
    writeLock(0xAA);
    energy.bank().addEnergy(1 * WH_NJ);
    EXPECT_EQ(readEnergy(), 2u); // latched
    EXPECT_EQ(readEnergy(), 2u);
    writeLock(0xAA); // re-latch
    EXPECT_EQ(readEnergy(), 3u);
    energy.bank().addEnergy(1 * WH_NJ);
    EXPECT_EQ(readEnergy(), 3u);
    writeLock(0xFF); // latch removed
    EXPECT_EQ(readEnergy(), 4u);
}

TEST_F(Energy, SharedByTwoSlaves)
{
    DeviceTypes::Dt51Energy energy(-3, 0);
    addEnergySlave(energy, 0);
    programShortAddress(1);
    addEnergySlave(energy, 1);
    energy.setActivePower(3600);
    TestClock::advance(4 * SECOND);
    processAll(); // process of both slaves: no double counting
    EXPECT_EQ(readEnergy(), 4u); // both answer the same value: no collision
}

TEST_F(Energy, EnergySavedAndRestored)
{
    DeviceTypes::Dt51Energy energy(-3, 0);
    Slave &slave = addEnergySlave(energy);
    energy.setActivePower(3600);
    TestClock::advance(10 * SECOND);
    slave.process();
    EXPECT_EQ(storage.writes, 0u); // not before the save interval

    TestClock::advance(DALI_ENERGY_SAVE_INTERVAL_US);
    slave.process(); // save requested
    TestClock::advance(DALI_NVM_SAVE_DELAY_US + 1000);
    slave.process(); // saved
    EXPECT_EQ(storage.writes, 1u);
    EXPECT_TRUE(storage.contains("mb202")); // no index: common for all logical units

    // power cycle
    DataLinkLayer::Loop otherDll;
    DeviceTypes::Dt51Energy restored(-3, 0);
    Slave other(otherDll);
    other.storage(storage);
    other.addDeviceType(restored);
    other.init();
    EXPECT_EQ(restored.bank().energy(), energy.bank().energy());
    EXPECT_GE(restored.bank().energy(), 40u);
}
