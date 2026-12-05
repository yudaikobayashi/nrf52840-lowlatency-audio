# nrf52840-lowlatency-audio

A low-latency wireless stereo audio link between two nRF52840 boards, using a proprietary 2.4 GHz protocol (Nordic ESB) instead of Bluetooth audio.
Intended for wireless headphone monitoring: about 5 ms of latency inside the devices, with no dropouts in testing.

## How it works

```
PC --USB audio--> TX (XIAO nRF52840) ==ESB 2 Mbps==> RX (nRF52840 SuperMini) --I2S--> PCM5102A --> headphones
```

- **TX** (`tx/`): appears as a 48 kHz / 16-bit stereo USB audio device. Each 1 ms USB frame (48 stereo samples) is encoded inside the USB callback and sent right away.
- **Codec** (`common/nicam.c`): NICAM-style near-instantaneous companding. Blocks of 16 samples share a 3-bit shift and carry 10-bit mantissas, giving 124-byte packets (2-byte sequence number + 122 bytes of audio), about 1 Mbps.
- **Radio**: ESB at 2 Mbps on channel 40 (2440 MHz), with ACK and up to 2 retransmissions. A lost packet becomes 1 ms of silence.
- **RX** (`rx/`): decodes into a FIFO and plays it through I2S at 47,619 Hz (32 MHz / 21 / 32; the nRF52840 cannot make exactly 48 kHz). A 4-point cubic (Catmull-Rom) interpolator absorbs both the rate difference and the crystal drift between the two boards. The read step is steered from the minimum FIFO fill over 16 ms windows, because packets arrive in bursts and it is the trough that underruns.
- I2S output uses 16-frame blocks (0.33 ms) with 4 in flight. The FIFO keeps a 64-frame margin for packets that occasionally arrive 1–1.3 ms late.

## Hardware

| Role | Board | Notes |
|---|---|---|
| TX | Seeed XIAO nRF52840 | USB only, no I2S |
| RX | nRF52840 SuperMini (nice!nano v2 compatible) | I2S BCK P0.17, LRCK P0.20, DIN P0.22; P0.13 switches VCC |
| DAC | PCM5102A module | no MCK needed |

Wiring: `docs/wiring.png`.

SuperMini quirks handled in the code: no 32 kHz crystal (uses the RC oscillator), no DC-DC inductor (DC-DC disabled), and I2S must use `PCLK32M` with the HFXO started by the app.

## Build and flash

Requires nRF Connect SDK v2.6.0 (paths in `tools/build.sh` assume `C:\ncs`). Both apps build for the `xiao_ble` board.

```
tools/build.sh tx        # or rx; add "pristine" for a clean build
tools\flash.ps1 tx       # or rx
```

`flash.ps1` enters the UF2 bootloader with a 1200-baud touch on the board's CDC ACM port and copies the image. The very first flash needs a double-tap on reset.

## Measuring

`tools/measure.py` plays test signals to the TX and records the DAC output through an audio interface. It reports latency, THD+N at 1 kHz, frequency response, noise floor and dropouts.

Pass the input device name as an argument if yours is not the default.

Results: THD+N about −59 dB (limited by the 10-bit codec, about 60 dB SNR), no dropouts. The in-device latency is about 5 ms. PC-to-output latency also includes the Windows USB audio buffer.

## Notes

- This is a hobby project. It transmits on 2.4 GHz with a proprietary protocol; check your local radio regulations. Many low-cost nRF52840 boards (including the SuperMini) carry no radio certification.
- The USB descriptors use the Zephyr project's test VID (0x2FE3) with arbitrary PIDs. Change them before shipping anything.

## License

MIT
