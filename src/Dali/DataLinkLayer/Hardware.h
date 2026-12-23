#pragma once
#include "Dali/Platform.h"
#include <queue>

#include "Dali/DataLinkLayer/AnswerCollector.h"
#include "Dali/DataLinkLayer/Base.h"
#include "Dali/Frame.h"
#include "Dali/Receiver/Base.h"
#include "Dali/Transmitter/Base.h"

namespace Dali
{
    namespace DataLinkLayer
    {
        /** Data link layer for a real bus (RMT on ESP32, PIO on RP2040). */
        class Hardware : public Base
        {
            friend class Receiver::Base;

            std::queue<Frame> _txQueue;
            std::queue<Frame> _rxQueue;

            Frame _txFrame;
            /** Answers of the slaves on this data link layer to the frame passed to the monitors right now. */
            AnswerCollector _answers;

            Transmitter::Base *_txTransmitter = nullptr;
            Receiver::Base *_rxReceiver = nullptr;

            bool _nextResponse = false;
            unsigned long _nextResponseTimer = 0;
            unsigned long _lastFrameReceived = 0;

            // bus state monitoring (debounced level of the RX pin)
            bool _busStateToSet = false;
            bool _busStateDebouncing = false;
            unsigned long _busStateChanged = 0;

            void processReceive();
            void processTransmit();
            void receivedFrame(Frame frame);
            void processBusState();

          public:
            bool transmitFrame(Frame frame) override;
            /** rxTaskCore: core of the RX task (ESP32 only), DALI_TASK_CORE_AUTO lets the library choose. */
            void init(uint tx, uint rx, int rxTaskCore = DALI_TASK_CORE_AUTO);
            void process() override;
            bool receiving();
            bool transmitting();
            bool busy() override;
            unsigned long &lastFrameReceived();
            /** true if the bus voltage is present (same as busState()). */
            bool connected();
            size_t transmitQueueSize();
            size_t receiveQueueSize();
        };
    } // namespace DataLinkLayer
} // namespace Dali
