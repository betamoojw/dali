#pragma once
#include <stddef.h>
#include "Dali/Platform.h"
#include "Dali/Outputs/Base.h"

namespace Dali
{
    class Slave;

    namespace DeviceTypes
    {
        /** Answer of a query, sent as 8 bit backward frame. No answer = NO. */
        struct Answer
        {
            bool send = false;
            uint8_t value = 0;

            void set(uint8_t v)
            {
                send = true;
                value = v;
            }
            void yes() { set(0xFF); }
        };

        /**
         * Extension of a slave for one device type (IEC 62386-2xx).
         * Attach it with Slave::addDeviceType(). Objects are created statically and must outlive the slave.
         */
        class Base
        {
            bool _dirty = false;

          protected:
            /** A non-volatile value (persistentData()) changed and has to be saved. */
            void markDirty() { _dirty = true; }

          public:
            virtual ~Base() = default;

            /** Device type number, e.g. 6 or 7. */
            virtual uint8_t type() const = 0;

            /** Hardware output of this device type, nullptr if none. Slave::process() calls its process(). */
            virtual Outputs::Base *output() { return nullptr; }

            /** Called by Slave::init(), before the memory banks are set up: memory banks of the device type can be added here. */
            virtual void init(Slave &slave) {}

            /** Called by every Slave::process() (in the DALI task). A device type attached to several slaves is called once per slave. */
            virtual void process(Slave &slave) {}

            /** Application extended configuration commands (224-254) must be received twice within 100 ms. */
            virtual bool isConfigCommand(uint8_t opcode) const { return false; }

            /**
             * Application extended command (224-255) after ENABLE DEVICE TYPE with this type.
             * Config commands are only passed after they were received twice.
             */
            virtual void handleCommand(Slave &slave, uint8_t opcode, Answer &answer) = 0;

            /** The arc power level of the slave changed (0 = off). */
            virtual void levelChanged(Slave &slave, uint8_t oldLevel, uint8_t newLevel) {}

            /**
             * RESET (32) was received. Called before the level is set to the reset value.
             * All scenes are removed as well, sceneRemoved() is not called for them.
             */
            virtual void reset(Slave &slave) {}

            // Scenes 0-15: the slave stores the level (Slave::sceneLevel()), the device type its additional values (e.g. colour).

            /** SET SCENE (DTR0) was received, the level is already stored. */
            virtual void sceneStored(Slave &slave, uint8_t scene) {}
            /** REMOVE FROM SCENE was received, the level is already MASK. */
            virtual void sceneRemoved(Slave &slave, uint8_t scene) {}
            /**
             * GO TO SCENE was received. Called before the level changes, also if the level stays the same
             * (no levelChanged() then) or the scene level is MASK.
             */
            virtual void sceneRecalled(Slave &slave, uint8_t scene) {}
            /** QUERY SCENE LEVEL was received. */
            virtual void sceneQueried(Slave &slave, uint8_t scene) {}

            /**
             * Non-volatile values to persist (max. Storage::Base::DATA_MAX_SIZE bytes), nullptr if there are none.
             * Stored per slave: loaded before init(), saved some time after a change (markDirty()).
             * A device type attached to several slaves must not use it.
             */
            virtual uint8_t *persistentData() { return nullptr; }
            virtual size_t persistentSize() const { return 0; }
            /** Layout version of the persistent data. Increment it when the layout changes, old data is then discarded. */
            virtual uint8_t persistentVersion() const { return 1; }
            /** Called after persistentData() was loaded from the storage, before init(). */
            virtual void persistentLoaded() {}

            bool dirty() const { return _dirty; }
            void clearDirty() { _dirty = false; }
        };
    } // namespace DeviceTypes
} // namespace Dali
