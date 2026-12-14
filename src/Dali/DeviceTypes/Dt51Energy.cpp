#include "Dt51Energy.h"
#include "Dali/Slave.h"

namespace Dali
{
    namespace DeviceTypes
    {
        static constexpr uint8_t QUERY_EXTENDED_VERSION_NUMBER = 255;

        void Dt51Energy::init(Slave &slave)
        {
            // also for further slaves: the bank is common for all logical units
            slave.addMemoryBank(_bank);
        }

        void Dt51Energy::integrate(unsigned long now)
        {
            if (_powerValid) _pendingNj += (uint64_t)_powerMw * (unsigned long)(now - _lastTime); // mW * us = nJ
            _lastTime = now;
        }

        void Dt51Energy::setActivePower(uint32_t milliwatt)
        {
            MutexLock lock(_mutex);
            integrate(micros()); // energy of the previous power up to now
            _powerMw = milliwatt;
            _powerValid = true;
        }

        void Dt51Energy::powerUnavailable()
        {
            MutexLock lock(_mutex);
            integrate(micros());
            _powerValid = false;
        }

        void Dt51Energy::process(Slave &slave)
        {
            uint64_t energyNj;
            bool powerValid;
            uint32_t powerMw;
            const unsigned long now = micros();
            {
                MutexLock lock(_mutex);
                integrate(now);
                energyNj = _pendingNj;
                _pendingNj = 0;
                powerValid = _powerValid;
                powerMw = _powerMw;
            }

            _bank.addEnergy(energyNj);
            if (powerValid)
                _bank.setPower(powerMw);
            else
                _bank.powerUnavailable();

            // save the energy at most every DALI_ENERGY_SAVE_INTERVAL_US, only if the shown value changed
            if (!_saveTimeStarted)
            {
                _saveTimeStarted = true;
                _lastSaveTime = now;
                _savedEnergy = _bank.energy();
            }
            if (_bank.energy() != _savedEnergy && (now - _lastSaveTime) >= DALI_ENERGY_SAVE_INTERVAL_US)
            {
                _bank.requestSave();
                _savedEnergy = _bank.energy();
                _lastSaveTime = now;
            }
        }

        void Dt51Energy::handleCommand(Slave &slave, uint8_t opcode, Answer &answer)
        {
            if (opcode == QUERY_EXTENDED_VERSION_NUMBER) answer.set(EXTENDED_VERSION);
        }
    } // namespace DeviceTypes
} // namespace Dali
