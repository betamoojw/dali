#pragma once
#include "Dali/Platform.h"
#if defined(DALI_ARCH_ESP32)
  #include "freertos/FreeRTOS.h"
  #include "freertos/semphr.h"
#elif defined(DALI_ARCH_RP2040)
  #include "pico/mutex.h"
#elif defined(DALI_ARCH_HOST)
  #include <mutex>
#endif

namespace Dali
{
    /** Small platform mutex, e.g. for values set from another task than the DALI process task. */
    class Mutex
    {
#if defined(DALI_ARCH_ESP32)
        SemaphoreHandle_t _mutex;
#elif defined(DALI_ARCH_RP2040)
        mutex_t _mutex;
#elif defined(DALI_ARCH_HOST)
        std::mutex _mutex;
#endif

      public:
        Mutex()
        {
#if defined(DALI_ARCH_ESP32)
            _mutex = xSemaphoreCreateMutex();
#elif defined(DALI_ARCH_RP2040)
            mutex_init(&_mutex);
#endif
        }
        Mutex(const Mutex &) = delete;
        Mutex &operator=(const Mutex &) = delete;

        void lock()
        {
#if defined(DALI_ARCH_ESP32)
            xSemaphoreTake(_mutex, portMAX_DELAY);
#elif defined(DALI_ARCH_RP2040)
            mutex_enter_blocking(&_mutex);
#elif defined(DALI_ARCH_HOST)
            _mutex.lock();
#endif
        }

        void unlock()
        {
#if defined(DALI_ARCH_ESP32)
            xSemaphoreGive(_mutex);
#elif defined(DALI_ARCH_RP2040)
            mutex_exit(&_mutex);
#elif defined(DALI_ARCH_HOST)
            _mutex.unlock();
#endif
        }
    };

    /** Locks a Mutex for the current scope. */
    class MutexLock
    {
        Mutex &_mutex;

      public:
        explicit MutexLock(Mutex &mutex) : _mutex(mutex) { _mutex.lock(); }
        ~MutexLock() { _mutex.unlock(); }
    };
} // namespace Dali
