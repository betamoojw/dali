#include "DaliBus.h"
#include "Dali/Storage/Ram.h"

using namespace Dali;

/** NVM variables (IEC 62386-102 Table 16): short/long address, groups, levels survive a power cycle. */
class NvmTest : public DaliBus
{
  protected:
    Storage::Ram storage;

    void SetUp() override
    {
        DaliBus::SetUp();
        unit.controlGearUnits = 2;
    }

    Slave &addGear(uint8_t index = 0)
    {
        return addSlaveWith(index, [this](Slave &slave) {
            slave.storage(storage);
        });
    }

    /** Lets the save delay expire. */
    void waitSave(Slave &slave)
    {
        TestClock::advance(DALI_NVM_SAVE_DELAY_US + 1000);
        slave.process();
    }
};

/** Power cycle: a new slave on a new bus with the same storage. */
struct PoweredOn
{
    DataLinkLayer::Loop dll;
    BusUnitInfo unit = twoUnits();
    Slave slave;

    static BusUnitInfo twoUnits()
    {
        BusUnitInfo info;
        info.controlGearUnits = 2;
        return info;
    }

    PoweredOn(Storage::Base &storage, uint8_t index = 0) : slave(dll, unit, index)
    {
        slave.storage(storage);
        slave.init();
    }
};

TEST_F(NvmTest, NothingSavedWithoutChange)
{
    Slave &slave = addGear();
    waitSave(slave);
    EXPECT_EQ(storage.writes, 0u);
    EXPECT_FALSE(storage.contains("g0nvm"));
}

TEST_F(NvmTest, DeferredSave)
{
    Slave &slave = addGear();
    programShortAddress(5);
    slave.process();
    EXPECT_EQ(storage.writes, 0u); // not saved immediately

    waitSave(slave);
    EXPECT_EQ(storage.writes, 1u);
    EXPECT_TRUE(storage.contains("g0nvm"));

    waitSave(slave);
    EXPECT_EQ(storage.writes, 1u); // nothing changed
}

TEST_F(NvmTest, SameValueIsNotSaved)
{
    Slave &slave = addGear();
    command(broadcast(), REMOVE_FROM_GROUP + 3); // not a member anyway
    setDtr0(254);
    command(broadcast(), DTR_AS_MAX); // already 254
    waitSave(slave);
    EXPECT_EQ(storage.writes, 0u);
}

TEST_F(NvmTest, SeveralChangesOneWrite)
{
    Slave &slave = addGear();
    programShortAddress(5);
    command(shortAddr(5), ADD_TO_GROUP + 1);
    command(shortAddr(5), ADD_TO_GROUP + 9);
    waitSave(slave);
    EXPECT_EQ(storage.writes, 1u);
}

TEST_F(NvmTest, RestoredAfterPowerCycle)
{
    Slave &slave = addGear();
    programShortAddress(17);
    command(shortAddr(17), ADD_TO_GROUP + 2);
    command(shortAddr(17), ADD_TO_GROUP + 15);
    setDtr0(200);
    command(shortAddr(17), DTR_AS_MAX);
    setDtr0(20);
    command(shortAddr(17), DTR_AS_MIN);
    setDtr0(100);
    command(shortAddr(17), DTR_AS_POWER_ON);
    uint32_t longAddress = slave.longAddress();
    slave.flush();

    PoweredOn after(storage);
    EXPECT_EQ(after.slave.shortAddress(), 17);
    EXPECT_EQ(after.slave.longAddress(), longAddress);
    EXPECT_EQ(after.slave.groups(), (1u << 2) | (1u << 15));
    EXPECT_EQ(after.slave.maxLevel(), 200);
    EXPECT_EQ(after.slave.minLevel(), 20);
    EXPECT_EQ(after.slave.powerOnLevel(), 100);
    EXPECT_EQ(after.slave.actualLevel(), 100); // power on level loaded before it is applied
}

TEST_F(NvmTest, PowerOnLevelLimitedByStoredMaxLevel)
{
    Slave &slave = addGear();
    setDtr0(150);
    command(broadcast(), DTR_AS_MAX);
    slave.flush(); // power on level stays 254

    PoweredOn after(storage);
    EXPECT_EQ(after.slave.actualLevel(), 150);
}

TEST_F(NvmTest, AnswersAfterPowerCycleOnTheBus)
{
    Slave &slave = addGear();
    programShortAddress(3);
    command(shortAddr(3), ADD_TO_GROUP + 4);
    slave.flush();
    slaves.clear(); // power off

    addGear(); // power on, same storage
    EXPECT_EQ(query(shortAddr(3), QUERY_MISSING_SHORT), Answer::none());
    EXPECT_EQ(query(group(4), QUERY_CONTROL_GEAR), Answer::yes());
    EXPECT_EQ(query(shortAddr(3), QUERY_GROUPS_0_7), Answer::of(0x10));
}

TEST_F(NvmTest, RandomiseIsSaved)
{
    Slave &slave = addGear();
    uint32_t before = slave.longAddress();
    special(SpecialCommand::INITIALISE, 0x00);
    special(SpecialCommand::RANDOMISE);
    ASSERT_NE(slave.longAddress(), before);
    slave.flush();

    PoweredOn after(storage);
    EXPECT_EQ(after.slave.longAddress(), slave.longAddress());
}

TEST_F(NvmTest, WithoutStoredDataNewRandomAddress)
{
    PoweredOn first(storage);
    PoweredOn second(storage);
    EXPECT_NE(first.slave.longAddress(), Slave::DALI_LONG_ADDRESS_NONE);
    EXPECT_NE(first.slave.longAddress(), second.slave.longAddress());
    EXPECT_EQ(storage.writes, 0u); // the generated address alone is not written
}

TEST_F(NvmTest, ResetIsSaved)
{
    Slave &slave = addGear();
    programShortAddress(9);
    command(shortAddr(9), ADD_TO_GROUP + 0);
    setDtr0(100);
    command(shortAddr(9), DTR_AS_MAX);
    slave.flush();

    command(broadcast(), DEVICE_RESET);
    slave.flush();

    PoweredOn after(storage);
    EXPECT_EQ(after.slave.shortAddress(), 9); // RESET keeps the short address
    EXPECT_EQ(after.slave.groups(), 0);
    EXPECT_EQ(after.slave.maxLevel(), 254);
    EXPECT_EQ(after.slave.longAddress(), Slave::DALI_LONG_ADDRESS_NONE);
}

TEST_F(NvmTest, LogicalUnitsHaveOwnRecords)
{
    Slave &gear0 = addGear(0);
    programShortAddress(1); // only gear 0 is created yet
    gear0.flush();
    Slave &gear1 = addGear(1);
    programShortAddress(2);
    gear1.flush();

    EXPECT_TRUE(storage.contains("g0nvm"));
    EXPECT_TRUE(storage.contains("g1nvm"));
    EXPECT_EQ(PoweredOn(storage, 0).slave.shortAddress(), 1);
    EXPECT_EQ(PoweredOn(storage, 1).slave.shortAddress(), 2);
}

TEST_F(NvmTest, DamagedRecordGivesDefaults)
{
    Slave &slave = addGear();
    programShortAddress(5);
    slave.flush();
    std::vector<uint8_t> *raw = storage.raw("g0nvm");
    ASSERT_NE(raw, nullptr);
    raw->back() ^= 0x01;

    PoweredOn after(storage);
    EXPECT_EQ(after.slave.shortAddress(), Slave::DALI_SHORT_ADDRESS_NONE);
    EXPECT_NE(after.slave.longAddress(), Slave::DALI_LONG_ADDRESS_NONE); // newly generated
}

TEST_F(NvmTest, InvalidValuesGiveDefaults)
{
    // valid CRC, but short address 64 and min > max
    const uint8_t data[] = {64, 0x12, 0x34, 0x56, 0x00, 0x01, 254, 200, 100};
    ASSERT_TRUE(storage.save("g0nvm", 1, data, sizeof(data)));

    PoweredOn after(storage);
    EXPECT_EQ(after.slave.shortAddress(), Slave::DALI_SHORT_ADDRESS_NONE);
    EXPECT_EQ(after.slave.groups(), 0);
    EXPECT_EQ(after.slave.minLevel(), 1);
    EXPECT_EQ(after.slave.maxLevel(), 254);
}

TEST_F(NvmTest, WithoutStorageNothingBreaks)
{
    Slave &slave = addSlave();
    programShortAddress(5);
    TestClock::advance(DALI_NVM_SAVE_DELAY_US + 1000);
    slave.process();
    slave.flush();
    EXPECT_EQ(slave.shortAddress(), 5);
}

TEST_F(NvmTest, SystemFailureLevelAndFadeDefaults)
{
    addGear();
    EXPECT_EQ(query(broadcast(), QUERY_FAIL_LEVEL), Answer::of(254));
    EXPECT_EQ(query(broadcast(), QUERY_FADE_SPEEDS), Answer::of(0x07)); // fade time 0, fade rate 7
    EXPECT_EQ(query(broadcast(), QUERY_EXT_FADE_TIME), Answer::of(0x00));
}

TEST_F(NvmTest, SetSystemFailureLevel)
{
    addGear();
    setDtr0(229);
    command(broadcast(), DTR_AS_FAIL);
    EXPECT_EQ(query(broadcast(), QUERY_FAIL_LEVEL), Answer::of(229));
    setDtr0(255); // MASK is allowed
    command(broadcast(), DTR_AS_FAIL);
    EXPECT_EQ(query(broadcast(), QUERY_FAIL_LEVEL), Answer::of(255));
}

TEST_F(NvmTest, SetFadeTimeAndRate)
{
    addGear();
    setDtr0(6);
    command(broadcast(), DTR_AS_FADE_TIME);
    setDtr0(3);
    command(broadcast(), DTR_AS_FADE_RATE);
    EXPECT_EQ(query(broadcast(), QUERY_FADE_SPEEDS), Answer::of(0x63));

    setDtr0(20); // above 15: 15
    command(broadcast(), DTR_AS_FADE_TIME);
    setDtr0(0); // 0: 1
    command(broadcast(), DTR_AS_FADE_RATE);
    EXPECT_EQ(query(broadcast(), QUERY_FADE_SPEEDS), Answer::of(0xF1));
}

TEST_F(NvmTest, SetFadeTimeSentOnceIsIgnored)
{
    addGear();
    setDtr0(6);
    sendOnce(broadcast(), DTR_AS_FADE_TIME);
    EXPECT_EQ(query(broadcast(), QUERY_FADE_SPEEDS), Answer::of(0x07));
}

TEST_F(NvmTest, SetExtendedFadeTime)
{
    addGear();
    setDtr0(0x4F);
    command(broadcast(), DTR_AS_EXT_FADE_TIME);
    EXPECT_EQ(query(broadcast(), QUERY_EXT_FADE_TIME), Answer::of(0x4F));
    setDtr0(0x50); // multiplier above 4: 0
    command(broadcast(), DTR_AS_EXT_FADE_TIME);
    EXPECT_EQ(query(broadcast(), QUERY_EXT_FADE_TIME), Answer::of(0x00));
}

TEST_F(NvmTest, FailureLevelAndFadeRestoredAfterPowerCycle)
{
    Slave &slave = addGear();
    setDtr0(229);
    command(broadcast(), DTR_AS_FAIL);
    setDtr0(6);
    command(broadcast(), DTR_AS_FADE_TIME);
    setDtr0(2);
    command(broadcast(), DTR_AS_FADE_RATE);
    setDtr0(0x23);
    command(broadcast(), DTR_AS_EXT_FADE_TIME);
    slave.flush();

    PoweredOn after(storage);
    EXPECT_EQ(after.slave.systemFailureLevel(), 229);
    EXPECT_EQ(after.slave.fadeTime(), 6);
    EXPECT_EQ(after.slave.fadeRate(), 2);
    EXPECT_EQ(after.slave.extendedFadeTime(), 0x23);
}

TEST_F(NvmTest, ResetRestoresFailureLevelAndFade)
{
    addGear();
    setDtr0(100);
    command(broadcast(), DTR_AS_FAIL);
    setDtr0(6);
    command(broadcast(), DTR_AS_FADE_TIME);
    command(broadcast(), DEVICE_RESET);
    EXPECT_EQ(query(broadcast(), QUERY_FAIL_LEVEL), Answer::of(254));
    EXPECT_EQ(query(broadcast(), QUERY_FADE_SPEEDS), Answer::of(0x07));
}

TEST_F(NvmTest, Version1RecordIsLoaded)
{
    // record of the first layout: short address 5, long address 0x123456, groups 0x0001, levels 254/1/254
    const uint8_t data[] = {5, 0x12, 0x34, 0x56, 0x00, 0x01, 254, 1, 254};
    ASSERT_TRUE(storage.save("g0nvm", 1, data, sizeof(data)));

    PoweredOn after(storage);
    EXPECT_EQ(after.slave.shortAddress(), 5);
    EXPECT_EQ(after.slave.longAddress(), 0x123456u);
    EXPECT_EQ(after.slave.systemFailureLevel(), 254); // defaults for the new variables
    EXPECT_EQ(after.slave.fadeRate(), 7);
}
