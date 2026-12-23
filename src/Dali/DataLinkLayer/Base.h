#pragma once
#include "Dali/Platform.h"
#include <functional>
#include <vector>

#include "Dali/Frame.h"

namespace Dali
{
    namespace DataLinkLayer
    {
        /**
         * Interface of a data link layer (one per bus). Master and slaves send through it
         * and receive all frames of the bus via registerMonitor().
         */
        class Base
        {
            std::vector<std::function<void(Frame)>> _callbackMonitors;
            std::function<void(bool)> _callbackBusStateChanged;
            bool _busState = false;

          protected:
            /** Passes a frame to all registered monitors. */
            void notifyMonitors(const Frame &frame)
            {
                for (std::function<void(Frame)> &callback : _callbackMonitors)
                    callback(frame);
            }

            /** Stores the debounced bus state and calls the bus state callback if it changed. */
            void setBusState(bool state)
            {
                if (_busState == state) return;
                _busState = state;
                if (_callbackBusStateChanged) _callbackBusStateChanged(state);
            }

          public:
            virtual ~Base() = default;

            /** Enqueues a frame for sending. false if the frame is invalid. */
            virtual bool transmitFrame(Frame frame) = 0;
            /** Processes the queues and calls the monitors. Call it cyclically, once per bus. */
            virtual void process() = 0;
            /** true while frames are queued or the bus is in use. */
            virtual bool busy() = 0;

            /** Registers a callback that receives every frame of the bus. */
            void registerMonitor(std::function<void(Frame)> callback)
            {
                _callbackMonitors.push_back(callback);
            }

            /** true if the bus voltage is present (debounced). */
            bool busState() const { return _busState; }

            /**
             * Sets the callback for the event bus state changed (only one, a new one replaces the old one).
             * It receives the new state: true = bus voltage present. Called from process().
             */
            void onBusStateChanged(std::function<void(bool)> callback)
            {
                _callbackBusStateChanged = callback;
            }
        };
    } // namespace DataLinkLayer
} // namespace Dali
