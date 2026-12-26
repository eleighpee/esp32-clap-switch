# ClapSwitch

Clap twice and a 220V 7W lamp turns on. Clap twice again and it turns off.
A push button does the same job. The OLED shows ON or OFF in big letters.

> **Danger: 220V can kill.** Get the project working on low voltage first, then follow the
> [mains checklist](#mains-checklist). If you haven't wired mains before, have a qualified
> electrician do or check that part.

The sketch is built for "ESP32 Dev Module" (ESP32 core 3.2.0) and runs on the real board. Double
claps, the OLED and the relay work together. Work through the mains checklist before using 220V.

This build's relay module turns on with a LOW signal, so the sketch has `RELAY_ACTIVE_HIGH = false`.

## Wiring

![ClapSwitch schematic](schematic.png)

| From | To | Notes |
|---|---|---|
| MAX9814 VDD | ESP32 3V3 | Not 5V |
| MAX9814 GND | ESP32 GND | |
| MAX9814 OUT | ESP32 GPIO34 | |
| MAX9814 GAIN | ESP32 3V3 | Sets 40dB, the lowest gain |
| Relay VCC | ESP32 3V3 | Powers the optocoupler |
| Relay GND (next to IN1) | ESP32 GND | |
| Relay JD-VCC | ESP32 VIN/5V | Powers the relay coil. Take the VCC to JD-VCC jumper off first |
| Relay GND (next to JD-VCC) | ESP32 GND | |
| Relay IN1 | ESP32 GPIO26 | On a multi-channel module, use relay 1's COM and NO |
| Push button, one side | ESP32 GPIO33 | No resistor needed |
| Push button, other side | ESP32 GND | On a 4-leg button, use two diagonally opposite legs |
| OLED SDA | ESP32 GPIO21 | |
| OLED SCL | ESP32 GPIO22 | |
| OLED VCC | ESP32 3V3 | |
| OLED GND | ESP32 GND | |
| Mains live | 1A fuse, then relay COM | |
| Relay NO | Lamp live | |
| Mains neutral | Lamp neutral | Straight to the lamp |

> **Take the jumper off between VCC and JD-VCC on the relay module.** With it on, 5V reaches the
> ESP32's 3V3 pin and can damage the board.

```
 LOW VOLTAGE

   MAX9814                  ESP32                  RELAY MODULE
   VDD  ------------------- 3V3 ------------------ VCC
   GAIN ------------------- 3V3
   GND  ------------------- GND ------------------ GND (both pins)
   OUT  ------------------- GPIO34
                            VIN/5V --------------- JD-VCC (jumper off)
                            GPIO26 --------------- IN1

   OLED                     ESP32                  PUSH BUTTON
   VCC  ------------------- 3V3
   GND  ------------------- GND ------------------ one side
   SDA  ------------------- GPIO21
   SCL  ------------------- GPIO22
                            GPIO33 --------------- other side

 ============ keep the two sides well apart ============

 220V MAINS

   LIVE ----[1A fuse]---- COM [relay] NO ---------- LAMP live
   NEUTRAL ---------------------------------------- LAMP neutral
```

Power the finished model from a USB phone charger plugged into the ESP32. The VIN/5V pin then
feeds the relay coil through JD-VCC. Don't connect a second 5V supply to VIN at the same time as USB.

## Upload

**The mains must be unplugged whenever the laptop is connected.**

1. In Arduino IDE, open `ClapSwitch/ClapSwitch.ino`.
2. If the board isn't listed, install **esp32 by Espressif Systems** in Boards Manager.
3. Choose **Tools > Board > ESP32 Dev Module**, then choose your port.
4. Click **Upload**. If it stops at "Connecting...", hold the board's BOOT button until it continues.
5. Wait 2 seconds after it starts, then clap twice.

`TUNING_MODE` must be `false` for the relay to switch. It is currently `false`.

The LED blinks after the first clap. The lamp switches about 0.65 seconds after the second clap,
because the sketch waits to be sure there isn't a third.

## Tune

1. Unplug the mains. Set `TUNING_MODE = true` at the top of the sketch and upload it.
   The relay stays off in this mode.
2. Watch the OLED:
   - **PEAK**: the loudest sound in the last 6 seconds.
   - **LIMIT**: the threshold a clap has to beat.
   - **LAMP**: what the lamp would do. Double claps and the button change it.
   - Graph: bars are the sound, the dotted line is the limit.

   The slim 128x32 screen only fits PEAK and the graph. For the background level too, open
   **Tools > Serial Plotter** at **115200** baud.
3. Clap from where you'll stand in the video, then talk and play your music.
4. Adjust `MIN_JUMP` so claps rise clearly above Threshold, while talking and music stay below it.
   About halfway between the two is a good start.
5. Set `TUNING_MODE = false` and upload again. The OLED then shows ON or OFF.

The mic turns its own gain down after a loud sound, so a second clap can look a little smaller
than the first. Leave some room for that.

## Fixes

**Claps are missed**
- The LED doesn't blink: lower `MIN_JUMP` (try 700), or move the mic closer.
- Claps are missed only when music is on: lower `BACKGROUND_RATIO` (try 2.0) or turn the music down.
- The LED blinks but the lamp doesn't switch: clap about 300ms apart, and don't talk straight afterwards.
- It fails in an echoey room: raise `CLAP_FADE_MS` (try 160).
- Level hardly moves in the plotter: check the mic wiring.

**It switches by itself**
- Raise `MIN_JUMP` (try 1400), then `BACKGROUND_RATIO` (try 3.5).
- Keep the mic away from the speaker, the relay and the mains wiring.
- If it switches again straight after the relay clicks, raise `RELAY_IGNORE_MS`.
- Two sharp, isolated knocks sound just like two claps, so they can still trigger it.

**The OLED is blank or garbled**
- Blank: check SDA and SCL aren't swapped, then try `OLED_ADDRESS = 0x3D`.
- Stretched or every other line missing: set `OLED_HEIGHT = 32`, for the slim 0.91" screen.
- Shifted sideways with noise at the edge: it is probably an SH1106 screen, which this sketch doesn't support.

**The button does nothing, or acts as if it's always pressed**
- Turn a 4-leg button by 90 degrees, and check it connects GPIO33 to GND.

**The ESP32 resets when the relay clicks**
- Use a good 5V charger (1A or more) and a short USB cable.
- Power the relay coil (JD-VCC) from VIN/5V, never from 3V3. Only the relay's VCC pin goes to 3V3.
- Add a 470uF capacitor (10V or higher) between VIN/5V and GND, with the stripe side to GND.
- If it only resets with the mains lamp connected, move the mains wires away from the ESP32 and mic wires.

**The relay is inverted (on when the OLED says OFF)**
- First check that the lamp is on NO, not NC.
- Then swap `RELAY_ACTIVE_HIGH` between `true` and `false`, and upload again.
- If a low-trigger module doesn't turn fully off, set its H/L jumper to H (if it has one) and use
  `RELAY_ACTIVE_HIGH = true`.
- High-trigger modules only: a 10k resistor from GPIO26 to GND keeps the relay off during startup.
  Don't fit it with a low-trigger module, because it would switch the relay on.

## Mains checklist

- [ ] Tested on low voltage first, with a battery and small bulb on COM and NO.
- [ ] Relay stays off at power-up, and after unplugging and reconnecting the power.
- [ ] Relay contacts are rated for at least 250V AC.
- [ ] 1A fuse fitted in the **live** wire, before the relay.
- [ ] Relay switches live, not neutral.
- [ ] All 220V parts are enclosed, including the relay's screw terminals and the solder joints under its board.
- [ ] Mains cable is clamped so a pull can't reach the terminals.
- [ ] Mains and low-voltage wires are kept apart.
- [ ] Any metal lamp or enclosure parts are earthed.
- [ ] Plugged into an RCD/GFCI protected socket if possible.

Every time:

- **Unplug from the wall before touching anything.** The lamp being off doesn't make it safe.
- **Never connect the laptop USB while the mains is plugged in.**
- Never leave it running unattended.
