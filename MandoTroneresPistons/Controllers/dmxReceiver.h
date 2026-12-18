#pragma once
#include <Arduino.h>
#include <util/atomic.h>
#include "../enviroment_pins.h"
#include "../enviroment_dmx.h"
#include "../configuration.h"
#include "freezeDiagnostics.h"

// Mega 2560 only. CQRobot RX-IO (D3) -> D19/RX1. UART0 stays free for USB.
// This receive-only driver owns USART1. Do not also use Serial1 or Conceptinetics.
class DmxReceiver
{
    static_assert(DMX_SLAVE_CHANNELS >= 16 && DMX_SLAVE_CHANNELS <= 512, "Check DMX channel count");
    static_assert(DMX_SLAVE_ADDRESS == -1 || (DMX_SLAVE_ADDRESS >= 1 &&
                  DMX_SLAVE_ADDRESS + DMX_SLAVE_CHANNELS - 1 <= 512), "Invalid DMX address");

    volatile uint8_t buffers[2][DMX_SLAVE_CHANNELS] = {};
    volatile uint8_t writing = 0;
    volatile uint16_t frames = 0, breaks = 0, overruns = 0, shortFrames = 0;
    volatile uint16_t publishedSize = 0;
    uint16_t slot = 0, count = 0;
    bool waitingForStart = false, collecting = false;
    uint8_t channels[DMX_SLAVE_CHANNELS] = {};

    void publish()
    {
#if DEBUG_FREEZE
        Freeze::rxActivity = 1;
#endif
        publishedSize = count;
        writing ^= 1;
        ++frames;
        collecting = false;
    }

public:
    uint16_t total = 0, breakCount = 0, lost = 0, incomplete = 0, size = 0;
    unsigned long lastFrame = 0;
    bool seen = false;

    void begin()
    {
        digitalWrite(RXEN_PIN, LOW);
        pinMode(RXEN_PIN, OUTPUT);
        pinMode(3, INPUT);
        pinMode(19, INPUT);
        if (DMX_SLAVE_ADDRESS == -1) return;
        UCSR1B = 0;
        UCSR1A = 0;
        UBRR1 = F_CPU / (16UL * 250000UL) - 1;
        UCSR1C = _BV(USBS1) | _BV(UCSZ11) | _BV(UCSZ10); // 250000 8N2
        UCSR1B = _BV(RXEN1) | _BV(RXCIE1);
    }

    void receive(uint8_t status, uint8_t data)
    {
        if (status & _BV(DOR1))
        {
            ++overruns;
            collecting = waitingForStart = false;
        }
        if (status & _BV(FE1))
        {
            ++breaks;
            if (collecting)
            {
                if (count < 16) ++shortFrames;
                else publish(); // A console may send fewer than 30 slots.
            }
            collecting = false;
            waitingForStart = true;
            return;
        }
        if (waitingForStart)
        {
            waitingForStart = false;
            collecting = (data == 0);
            slot = count = 0;
            return;
        }
        if (!collecting || ++slot < DMX_SLAVE_ADDRESS) return;
        buffers[writing][count++] = data;
        if (count == DMX_SLAVE_CHANNELS) publish();
    }

    void poll()
    {
        bool fresh = false;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE)
        {
            breakCount = breaks;
            lost = overruns;
            incomplete = shortFrames;
            if (frames != total)
            {
                total = frames;
                size = publishedSize;
                const uint8_t ready = writing ^ 1;
                for (uint16_t i = 0; i < size; ++i) channels[i] = buffers[ready][i];
                fresh = true;
            }
        }
        if (fresh)
        {
            lastFrame = millis();
            seen = true;
        }
    }

    uint8_t getChannelValue(int channel) const
    {
        return channel > 0 && channel <= size ? channels[channel - 1] : 0;
    }
};

extern DmxReceiver dmx_slave;
ISR(USART1_RX_vect)
{
    const uint8_t status = UCSR1A;
    const uint8_t data = UDR1;
    dmx_slave.receive(status, data);
}
