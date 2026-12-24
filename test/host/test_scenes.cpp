#include <vector>

#include "DaliBus.h"
#include "RecordingOutput.h"
#include "Dali/DeviceTypes/Dt6Led.h"
#include "Dali/Storage/Ram.h"

using namespace Dali;

/** Device type with one non-volatile value per scene, like the colour of DT8. Records the calls. */
class SceneDeviceType : public DeviceTypes::Base
{
  public:
    uint8_t values[16] = {};
    uint8_t current = 0;
    uint8_t valueAtInit = 0;
    int loaded = 0;
    std::vector<int> stored, removed, recalled, queried;
    std::vector<uint8_t> levelAtRecall;

    uint8_t type() const override { return 8; }
    void init(Slave &) override { valueAtInit = values[0]; }
    void handleCommand(Slave &, uint8_t, DeviceTypes::Answer &) override {}

    void sceneStored(Slave &, uint8_t scene) override
    {
        stored.push_back(scene);
        values[scene] = current;
        markDirty();
    }
    void sceneRemoved(Slave &, uint8_t scene) override { removed.push_back(scene); }
    void sceneRecalled(Slave &slave, uint8_t scene) override
    {
        recalled.push_back(scene);
        levelAtRecall.push_back(slave.actualLevel());
        current = values[scene];
    }
    void sceneQueried(Slave &, uint8_t scene) override { queried.push_back(scene); }

    uint8_t *persistentData() override { return values; }
    size_t persistentSize() const override { return sizeof(values); }
    void persistentLoaded() override { loaded++; }
};

class SceneTest : public DaliBus
{
  protected:
    Storage::Ram storage;

    Slave &addGear(DeviceTypes::Base *deviceType = nullptr)
    {
        return addSlaveWith(0, [&](Slave &slave) {
            slave.storage(storage);
            if (deviceType) slave.addDeviceType(*deviceType);
        });
    }

    void storeScene(uint8_t scene, uint8_t level)
    {
        setDtr0(level);
        command(broadcast(), DTR_AS_SCENE + scene);
    }

    void waitSave(Slave &slave)
    {
        TestClock::advance(DALI_NVM_SAVE_DELAY_US + 1000);
        slave.process();
    }
};

TEST_F(SceneTest, DefaultIsMask)
{
    addGear();
    for (uint8_t scene = 0; scene < 16; scene++)
        EXPECT_EQ(query(broadcast(), QUERY_SCENE_LEVEL + scene), Answer::of(255));
}

TEST_F(SceneTest, StoreAndRecallAllScenes)
{
    Slave &slave = addGear();
    for (uint8_t scene = 0; scene < 16; scene++) storeScene(scene, 100 + scene);
    for (uint8_t scene = 0; scene < 16; scene++)
    {
        EXPECT_EQ(query(broadcast(), QUERY_SCENE_LEVEL + scene), Answer::of(100 + scene));
        command(broadcast(), GO_TO_SCENE + scene);
        EXPECT_EQ(slave.actualLevel(), 100 + scene);
    }
}

TEST_F(SceneTest, StoreSentOnceIsIgnored)
{
    Slave &slave = addGear();
    setDtr0(100);
    sendOnce(broadcast(), DTR_AS_SCENE + 3);
    EXPECT_EQ(slave.sceneLevel(3), 255);
}

TEST_F(SceneTest, RemoveFromScene)
{
    Slave &slave = addGear();
    storeScene(3, 100);
    storeScene(4, 110);
    sendOnce(broadcast(), REMOVE_FROM_SCENE + 3);
    EXPECT_EQ(slave.sceneLevel(3), 100); // must be sent twice
    command(broadcast(), REMOVE_FROM_SCENE + 3);
    EXPECT_EQ(slave.sceneLevel(3), 255);
    EXPECT_EQ(slave.sceneLevel(4), 110);
}

TEST_F(SceneTest, MaskKeepsLevel)
{
    Slave &slave = addGear();
    arc(broadcast(), 80);
    command(broadcast(), GO_TO_SCENE + 5);
    EXPECT_EQ(slave.actualLevel(), 80);
}

TEST_F(SceneTest, LevelIsLimitedOnRecall)
{
    Slave &slave = addGear();
    storeScene(0, 250);
    storeScene(1, 10);
    storeScene(2, 0);
    setDtr0(200);
    command(broadcast(), DTR_AS_MAX);
    setDtr0(50);
    command(broadcast(), DTR_AS_MIN);

    command(broadcast(), GO_TO_SCENE + 0);
    EXPECT_EQ(slave.actualLevel(), 200);
    command(broadcast(), GO_TO_SCENE + 1);
    EXPECT_EQ(slave.actualLevel(), 50);
    command(broadcast(), GO_TO_SCENE + 2);
    EXPECT_EQ(slave.actualLevel(), 0);
    EXPECT_EQ(slave.sceneLevel(0), 250); // stored value is unchanged
}

TEST_F(SceneTest, RecallSetsOutput)
{
    RecordingOutput output;
    DeviceTypes::Dt6Led dt6{output};
    addGear(&dt6);
    storeScene(1, 0);
    storeScene(2, 254);
    command(broadcast(), GO_TO_SCENE + 1);
    EXPECT_FLOAT_EQ(output.last(), 0.0f);
    command(broadcast(), GO_TO_SCENE + 2);
    EXPECT_FLOAT_EQ(output.last(), 1.0f);
}

TEST_F(SceneTest, ResetRemovesScenesAndIsSaved)
{
    Slave &slave = addGear();
    storeScene(0, 100);
    storeScene(15, 100);
    slave.flush();
    command(broadcast(), DEVICE_RESET);
    EXPECT_EQ(slave.sceneLevel(0), 255);
    EXPECT_EQ(slave.sceneLevel(15), 255);
    slave.flush();
    slaves.clear();
    EXPECT_EQ(addGear().sceneLevel(0), 255);
}

TEST_F(SceneTest, DeferredSaveAndPowerCycle)
{
    Slave &slave = addGear();
    storeScene(0, 0);
    storeScene(7, 123);
    slave.process();
    EXPECT_EQ(storage.writes, 0u);
    waitSave(slave);
    EXPECT_EQ(storage.writes, 1u); // only the scenes, both in one write
    EXPECT_TRUE(storage.contains("g0scn"));

    storeScene(7, 123); // same value
    waitSave(slave);
    EXPECT_EQ(storage.writes, 1u);

    slaves.clear();
    Slave &after = addGear();
    EXPECT_EQ(after.sceneLevel(0), 0);
    EXPECT_EQ(after.sceneLevel(1), 255);
    EXPECT_EQ(after.sceneLevel(7), 123);
}

TEST_F(SceneTest, DamagedSceneRecordKeepsAddress)
{
    Slave &slave = addGear();
    programShortAddress(5);
    storeScene(7, 123);
    slave.flush();
    storage.raw("g0scn")->back() ^= 0x01;

    slaves.clear();
    Slave &after = addGear();
    EXPECT_EQ(after.shortAddress(), 5);
    EXPECT_EQ(after.sceneLevel(7), 255);
}

TEST_F(SceneTest, WithoutStorage)
{
    Slave &slave = addSlave();
    storeScene(2, 100);
    waitSave(slave);
    slave.flush();
    EXPECT_EQ(slave.sceneLevel(2), 100);
}

// --- device types -----------------------------------------------------------

TEST_F(SceneTest, DeviceTypeIsCalled)
{
    SceneDeviceType dt;
    addGear(&dt);
    storeScene(2, 100);
    query(broadcast(), QUERY_SCENE_LEVEL + 3);
    command(broadcast(), REMOVE_FROM_SCENE + 4);
    EXPECT_EQ(dt.stored, std::vector<int>{2});
    EXPECT_EQ(dt.queried, std::vector<int>{3});
    EXPECT_EQ(dt.removed, std::vector<int>{4});
    EXPECT_TRUE(dt.recalled.empty());
}

TEST_F(SceneTest, DeviceTypeIsRecalledBeforeLevelAndWithSameLevel)
{
    SceneDeviceType dt;
    addGear(&dt);
    dt.current = 11;
    storeScene(1, 100);
    dt.current = 22;
    storeScene(2, 100);

    command(broadcast(), GO_TO_SCENE + 1);
    EXPECT_EQ(dt.levelAtRecall.back(), 254); // level not changed yet
    EXPECT_EQ(dt.current, 11);
    command(broadcast(), GO_TO_SCENE + 2); // same level, other value
    EXPECT_EQ(dt.current, 22);
}

TEST_F(SceneTest, DeviceTypeValuesSurvivePowerCycle)
{
    SceneDeviceType dt;
    Slave &slave = addGear(&dt);
    dt.current = 42;
    storeScene(0, 100);
    slave.process();
    EXPECT_FALSE(storage.contains("g0dt8"));
    waitSave(slave);
    EXPECT_TRUE(storage.contains("g0dt8"));
    EXPECT_FALSE(dt.dirty());

    slaves.clear();
    SceneDeviceType after;
    addGear(&after);
    EXPECT_EQ(after.loaded, 1);
    EXPECT_EQ(after.valueAtInit, 42); // loaded before init()
}

TEST_F(SceneTest, FlushSavesDeviceTypeChange)
{
    SceneDeviceType dt;
    Slave &slave = addGear(&dt);
    storeScene(0, 255); // level unchanged, only the device type has a change
    slave.flush();
    EXPECT_TRUE(storage.contains("g0dt8"));
    EXPECT_FALSE(storage.contains("g0scn"));
}
