#pragma once
#include "dmxReceiver.h"
#include "../Classes/pistoNeumatic.cpp"

void updateDmxDiagnostics(const DmxReceiver &dmx, bool timeline,
                          PistoNeumatic &p1, PistoNeumatic &p2, PistoNeumatic &p3,
                          PistoNeumatic &p4, PistoNeumatic &p5, PistoNeumatic &p6)
{
    const unsigned long now = millis();
    const unsigned long age = now - dmx.lastFrame;
#if DEBUG_HEARTBEAT
    static unsigned long lastBlink = 0;
    static bool led = false;
    if (now - lastBlink >= (dmx.seen && age < 1000UL ? 100UL : 500UL))
    {
        lastBlink = now;
        led = !led;
        digitalWrite(LED_BUILTIN, led ? HIGH : LOW);
    }
#endif
#if DEBUG_DMX_USB
    // Drain in small chunks so a full USB UART transmit buffer never stalls motion.
    static char line[352];
    static size_t sent = 0, length = 0;
    static unsigned long lastReport = 0, loops = 0;
    static uint16_t previous = 0;
    ++loops;
    if (sent < length)
    {
        const size_t space = Serial.availableForWrite();
        if (space) sent += Serial.write((const uint8_t *)line + sent, min(space, length - sent));
        return;
    }
    if (now - lastReport < 500UL) return;
    lastReport = now;
    PistoNeumatic *pistons[] = {&p1, &p2, &p3, &p4, &p5, &p6};
    char states[7] = {}, automatic[7] = {};
    for (uint8_t i = 0; i < 6; ++i)
    {
        states[i] = pistons[i]->getState() == Open ? '1' : '0';
        automatic[i] = pistons[i]->getAutoActive() ? '1' : '0';
    }
    const uint16_t delta = dmx.total - previous;
    previous = dmx.total;
    length = snprintf_P(line, sizeof(line),
        PSTR("ms=%lu loops=%lu frames=%u age=%ld slots=%u break=%u short=%u overrun=%u show=%u open=%s auto=%s ch="),
        now, loops, delta, dmx.seen ? (long)age : -1L, dmx.size, dmx.breakCount,
        dmx.incomplete, dmx.lost, (unsigned)timeline, states, automatic);
    for (int i = 1; i <= 16 && length < sizeof(line); ++i)
        length += snprintf_P(line + length, sizeof(line) - length, PSTR("%u%c"),
                             (unsigned)dmx.getChannelValue(i), i == 16 ? '\n' : ',');
#if DEBUG_FREEZE
    if (length && length < sizeof(line))
    {
        --length; // replace the channel list's newline
        length += snprintf_P(line + length, sizeof(line) - length,
            PSTR(" vccMv=%lu minMv=%lu lowMv=%lu on=%u off=%u gap10ms=%u stallStage=%u\n"),
            Freeze::millivolts(Freeze::sample), Freeze::millivolts(Freeze::intervalPeak),
            Freeze::millivolts(Freeze::peak), Freeze::opened, Freeze::closed,
            (unsigned)Freeze::worstTicks, (unsigned)Freeze::firstStall);
        Freeze::intervalPeak = Freeze::opened = Freeze::closed = 0;
    }
#endif
    if (length >= sizeof(line)) length = sizeof(line) - 1;
    sent = 0;
    loops = 0;
#endif
}
