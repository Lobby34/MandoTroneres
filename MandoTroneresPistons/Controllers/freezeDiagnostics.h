#pragma once
#include <Arduino.h>
#include <util/atomic.h>

// Mega 2560 only. Reserve Timer5 (PWM 44-46) and the ADC while enabled.
namespace Freeze
{
enum Stage : uint8_t {
    Setup = 1, Scheduler, Receiver, Report, Commands, HeadPair,
    Piston1, Piston2, Piston3, Piston4, Piston5, Piston6, Complete, ClockStopped
};

#if DEBUG_FREEZE
// No EEPROM writes. A reset with SRAM intact can preserve this record.
// The stage is updated independently so even a stop with interrupts masked
// can leave a clue more recent than the last 10 ms timer sample.
struct Record {
    uint32_t magic, ms;
    uint16_t boots, frames, adc, peak;
    uint8_t stage, stalled, outputs, rxActive, check;
};
static volatile Record saved __attribute__((section(".noinit")));
static volatile uint8_t live __attribute__((section(".noinit")));
static volatile uint8_t inverse __attribute__((section(".noinit")));
// Separate from the timer sample so a reset within 10 ms of a command
// doesn't hide the change. The sign of the pin indicates open (+) or close (-).
struct Change { uint32_t ms, invertedMs; int8_t pin, invertedPin; };
static volatile Change change __attribute__((section(".noinit")));
static const uint32_t recordMagic = 0x54524E32UL;

inline void noteChange(uint8_t pin, bool opening)
{
    const uint32_t now = millis();
    const int8_t code = opening ? pin : -pin;
    change.pin = 0;
    change.ms = now;
    change.invertedMs = ~now;
    change.invertedPin = ~code;
    change.pin = code;
}
static volatile uint8_t progressed, idleTicks, worstTicks, firstStall;
static volatile uint16_t frameCount, sample, peak;
static volatile uint8_t rxActivity;
static uint16_t intervalPeak;
static uint16_t opened, closed;

inline void mark(Stage stage)
{
    live = stage;
    inverse = (uint8_t)~stage;
}

static uint8_t checksum()
{
    const volatile uint8_t *p = (const volatile uint8_t *)&saved;
    uint8_t sum = 0xA7;
    for (uint8_t i = 0; i < offsetof(Record, check); ++i)
        sum = (uint8_t)((sum << 1) | (sum >> 7)) ^ p[i];
    return sum;
}

static uint32_t millivolts(uint16_t raw)
{
    // Nominal 1.1 V bandgap, uncalibrated. Zero means no sample yet.
    return raw ? 1126400UL / raw : 0;
}

static void begin()
{
    const bool recognized = saved.magic == recordMagic;
    const bool valid = recognized && saved.check == checksum() &&
        saved.stage >= Setup && saved.stage <= Complete && saved.stalled <= ClockStopped &&
        saved.rxActive <= 1 && saved.outputs <= 63 && saved.adc <= saved.peak && saved.peak <= 1023;
    const uint16_t boots = valid ? saved.boots + 1 : 1;
#if DEBUG_DMX_USB
    Serial.print(F("RAM boot="));
    Serial.print(boots);
    if (valid)
    {
        Serial.print(F(" prevMs=")); Serial.print(saved.ms);
        Serial.print(F(" prevFrames=")); Serial.print(saved.frames);
        Serial.print(F(" prevStage="));
        Serial.print((live ^ inverse) == 255 && live >= Setup && live <= Complete ? live : 0);
        Serial.print(F(" tickStage=")); Serial.print(saved.stage);
        Serial.print(F(" stallStage=")); Serial.print(saved.stalled);
        Serial.print(F(" rx100ms=")); Serial.print(saved.rxActive);
        Serial.print(F(" prevOpen="));
        for (uint8_t i = 0; i < 6; ++i) Serial.print((saved.outputs >> i) & 1);
        const int pin = change.pin;
        if (abs(pin) >= 48 && abs(pin) <= 53 && change.invertedPin == ~pin &&
            change.invertedMs == ~change.ms)
        {
            Serial.print(F(" lastCmdMs=")); Serial.print(change.ms);
            Serial.print(pin > 0 ? F(" openPin=") : F(" closePin="));
            Serial.print(abs(pin));
        }
        Serial.print(F(" vccMv=")); Serial.print(millivolts(saved.adc));
        Serial.print(F(" lowMv=")); Serial.println(millivolts(saved.peak));
    }
    else Serial.println(recognized ? F(" previous=invalid") : F(" previous=unavailable"));
#endif
    change.pin = 0;
    saved.magic = 0;
    saved.boots = boots;
    mark(Setup);
    // AVcc reference, internal bandgap (MUX5:0 = 011110).
    ADCSRB = 0;
    ADMUX = _BV(REFS0) | 0x1E;
    ADCSRA = _BV(ADEN) | _BV(ADSC) | _BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0);
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE)
    {
        TCCR5B = 0;
        TCCR5A = 0;
        TCNT5 = 0;
        OCR5A = F_CPU / 64UL / 100UL - 1;
        TIFR5 = _BV(OCF5A);
        TIMSK5 = _BV(OCIE5A);
        TCCR5B = _BV(WGM52) | _BV(CS51) | _BV(CS50);
    }
}

inline void poll(uint16_t frames)
{
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { frameCount = frames; }
    if (ADCSRA & _BV(ADSC)) return;
    const uint16_t raw = ADC;
    ADCSRA |= _BV(ADSC);
    static uint8_t settling = 8;
    if (settling) { --settling; return; }
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE)
    {
        sample = raw;
        if (raw > peak) peak = raw;
    }
    if (raw > intervalPeak) intervalPeak = raw;
}

inline void finish()
{
    mark(Complete);
    progressed = 1;
}

// Runs independently of loop() and Timer0. No printing or recovery in ISR.
inline void tick()
{
    const uint32_t now = millis();
    static uint32_t lastMs;
    static uint8_t clockTicks, rxTicks = 255;
    if (now != lastMs) clockTicks = 0;
    else if (clockTicks < 255) ++clockTicks;
    lastMs = now;
    if (rxActivity) rxTicks = 0;
    else if (rxTicks < 255) ++rxTicks;
    rxActivity = 0;
    if (progressed) idleTicks = 0;
    else if (idleTicks < 255) ++idleTicks;
    progressed = 0;
    if (idleTicks > worstTicks) worstTicks = idleTicks;
    if (idleTicks >= 25 || clockTicks >= 25)
    {
        if (!firstStall) firstStall = idleTicks >= 25 ? live : (uint8_t)ClockStopped;
#if DEBUG_HEARTBEAT
        static uint8_t phase;
        if (phase < 10 || (phase >= 20 && phase < 30)) PORTB |= _BV(PB7);
        else PORTB &= ~_BV(PB7);
        if (++phase == 100) phase = 0;
#endif
    }
    // Freeze the first stall record even if execution resumes later.
    if (saved.magic == recordMagic && saved.stalled) return;
    saved.ms = now;
    saved.frames = frameCount;
    saved.adc = sample;
    saved.peak = peak;
    saved.stage = live;
    saved.stalled = firstStall;
    saved.rxActive = rxTicks < 10;
    // Sample active-low output latches on Mega D49,48,51,50,53,52.
#if PISTON_OUTPUTS_ENABLED
    static_assert(PISTON_1_PIN == 49 && PISTON_2_PIN == 48 && PISTON_3_PIN == 51 &&
                  PISTON_4_PIN == 50 && PISTON_5_PIN == 53 && PISTON_6_PIN == 52,
                  "Update the diagnostic output mapping for these pins");
    const uint8_t b = ~PORTB;
    saved.outputs = (~PORTL & 3) | (b & 12) | ((b & 3) << 4);
#else
    saved.outputs = 0;
#endif
    saved.magic = recordMagic;
    saved.check = checksum();
}
#else
inline void begin() {}
inline void mark(Stage) {}
inline void poll(uint16_t) {}
inline void finish() {}
#endif
}

#if DEBUG_FREEZE
ISR(TIMER5_COMPA_vect) { Freeze::tick(); }
#endif
