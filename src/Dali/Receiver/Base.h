#pragma once
#include "Dali/Frame.h"
#include "Dali/defines.h"
#include "Dali/Platform.h"

namespace Dali
{
    namespace DataLinkLayer { class Hardware; }

    namespace Receiver
    {
        class Base
        {
            friend class DataLinkLayer::Hardware;

          protected:
            uint _pin;
            bool _receiving = false;
            unsigned long _lastTime = 0;
            DataLinkLayer::Hardware *_dll;

            void startReceiving();
            void expireReceiving();
            void receivedFrame(Frame frame);

          public:
            Base(DataLinkLayer::Hardware *dll, uint pin) : _pin(pin), _dll(dll) {}
            bool receiving();
            unsigned long lastReceiving();
            virtual void process();
            uint pin() { return _pin; };
            /** Current level of the RX pin: true = bus active (low) or no bus voltage. */
            virtual bool lineActive();
        };
    } // namespace Receiver

} // namespace Dali