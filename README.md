# DubVoxBox

> ## 🎛️ Musician? Start with the [sound guide](docs/guide/README.md)
>
> **This README is for developers.** The description for musicians is in the **[sound guide](docs/guide/README.md)**: how the box sounds and how to play it, one page per feature, with pictures of what goes in and what comes out.

A tabletop effects box for voice and melodica (delay, tone and reverb, with an analog dry path), built on the ESP32 Audio Kit.

![The first version of DubVoxBox: the front panel with hand-painted labels](docs/img/dubvoxbox-v1.jpg)

The first version of the device, a real photo.

▶️ **Video:** [I Built a Dub Effects Box with an ESP32 | DIY Delay & Reverb](https://www.youtube.com/watch?v=6WXTeMKXkpk) on YouTube.

This is the first version of the device. It plays: delay, TONE, reverb, the pedal, the CLIP LED and the analog dry path work on the hardware and were checked by ear. The sound may still be tuned.

## Documentation

- [Sound guide](docs/guide/README.md): for musicians, what the box does and how to play it.
- [Manual page](DubVoxBox_manual_page.svg), version 1.0: the signal flow, the front panel and the controls on one page.
- [Building the device](docs/building.md): parts, changes to the board, wiring, flashing.
- [Serial console](docs/console.md): what the box prints, its commands, and the build without them.
- [Analog path](docs/analog/README.md): the circuit, calculations and measurements.
- [Testing on the hardware](docs/hardware-testing.md): measuring the box through a USB mixer.
- [Specification](SPEC.md), [FX core plan](FX_CORE_PLAN.md), [device plan](DEVICE_PLAN.md) and the task [briefs](tasks/README.md): what the box should do and how it was built.
- [Contributing](CONTRIBUTING.md) and [coding standards](CODING_STANDARDS.md).

## License

DubVoxBox is available under the [MIT License](LICENSE).

## Building and testing

The project uses [PlatformIO](https://platformio.org/). `make` lists the shortcuts:

- `make box`: build and upload the box firmware; `make box-quiet`: the same with no serial output; `make build`: build only; `make monitor`: the serial console.
- `make upload-codec-check`, `make codec-check`: the codec path check on the box, through a USB mixer. Before any test on the hardware, read [docs/hardware-testing.md](docs/hardware-testing.md): the connections are physical, so check the USB devices and the whole signal path before every series.
- `make device-bench`: the CPU load measured on the board; `make pot-check`, `make upload-pot-check`: the potentiometer check, a bring-up tool.
- `make test`: the native tests; `make check`: every test and build, with a short summary; `make bench`: the host performance check.
- `make renders`: every example scenario in `tools/render/examples/` to `renders/<name>.wav` and `.svg` (overwriting earlier ones); `make render SCENARIO=<name> [TARGET=<target>]` for one.
