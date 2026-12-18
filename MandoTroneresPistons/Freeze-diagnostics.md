# Mega 2560 freeze capture

Start with the relay module disconnected and the mechanism secured, with valve
power and compressed air isolated and stored pressure released. Verify the
module supply rating before reconnecting it. A 5 V VCC or JD-VCC input must
never receive 24 V. Reset can immediately reapply active DMX commands.

1. Keep the 115200 baud monitor open throughout. Reopening it may reset the Mega.
2. With loads isolated, run the DMX sequence and press RESET once to check
   whether this board preserves a RAM record. Save the BOOT and RAM lines.
3. During a failure, observe L for several seconds. Note whether USB disappears.
   If safe, keep the Mega powered and press RESET **once** with the monitor
   still open. Copy the last few reports and the next BOOT and RAM lines.
   A second reset can replace the record. Always prioritize securing the
   mechanism over preserving evidence.

| L LED | Interpretation |
|---|---|
| Regular fast blink | Main loop sees recent DMX. If logs stop, check the serial path. |
| Regular slow blink | Main loop runs without recent DMX for at least 1 s. |
| Two quick flashes, pause, repeat | Timer5 still runs but the loop or millis() stopped advancing for about 250 ms. |
| Fixed on or off | Inconclusive. Possible interrupt lockout, lost power, reset held, or CPU/timer failure. |

## What survives a reset

The RAM line reports the first detected stall, or the latest 10 ms sample if
none was detected. A RAM boot count only continues across valid retained records.
Power loss, bootloader activity, a reset during an update or a new firmware
layout can invalidate RAM. The checksum is a sanity check. Neither a missing
record nor a particular checkpoint proves the electrical cause.

- `prevStage` is the latest main-loop checkpoint before reset. Zero means
  unavailable. It may be newer than the saved timer sample.
- `tickStage` is the checkpoint seen by Timer5 at the saved sample.
  `stallStage` latches the first detected stall. Zero means none observed.
  If the loop recovered, the first stall may predate the final failure.
- `prevMs` and `prevFrames` are uptime and frames consumed by the loop at the
  sample. The 16-bit frame count wraps. `rx100ms=1` means the USART1 interrupt
  published a DMX frame in roughly the preceding 100 ms. During a loop stall
  this indicates reception continued independently.
- `prevOpen` reads the six active-low output latches in piston order, without
  physical feedback. It is all zeros when piston outputs are disabled.
- `lastCmdMs` and `openPin` or `closePin` identify the last changed command,
  even with outputs disabled. It can be newer than `prevMs` because the timer
  samples every 10 ms and stops recording at the first stall. Commands sharing
  one timestamp can affect multiple pins. Only the last is shown.
- `previous=invalid` means the checksum or field ranges failed validation.
  The new record layout discards previous firmware versions' RAM records.

| Stage | Code path |
|---|---|
| 1 | Setup after diagnostics start |
| 2 | Scheduler including timeline and automatic callbacks |
| 3 | DMX polling and ADC sampling |
| 4 | Heartbeat and serial diagnostics |
| 5 | Timeline and show command selection |
| 6 | Head pair |
| 7–12 | Individual pistons 1–6 respectively |
| 13 | Loop completed |
| 14 | Timer5 ran while millis() stopped advancing and loop completions continued |

## Live reports

- `on` and `off` count commanded transitions during each report interval,
  including changes between printed states. State changes can still be counted
  with outputs disabled.
- `vccMv`, `minMv` and `lowMv` estimate the Mega AVcc at the latest sample,
  minimum this interval and minimum since startup respectively. Zero indicates
  unavailable. Compare trends against an unloaded baseline. The uncalibrated
  internal reference can be inaccurate and short dips can escape sampling.
  No measurement is made of the valve supply or barrel jack.
- `gap10ms` counts the longest run of Timer5 intervals without a completed
  loop since startup, capped at 255. It cannot measure time with interrupts
  disabled. `stallStage` stays set after a detected stall even if the loop resumes.

Set `DEBUG_FREEZE` to 0 in configuration.h to release Timer5 (PWM pins 44–46)
and the ADC. The capture uses no EEPROM, watchdog or automatic recovery.
