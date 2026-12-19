# VocalFxBox

> ## 🎛️ Musician? Start with the [sound guide](docs/guide/README.md)
>
> **This README is for developers.** The description for musicians is in the **[sound guide](docs/guide/README.md)**: how the box sounds and how to play it, one page per feature, with pictures of what goes in and what comes out.

A tabletop effects box for voice and melodica (delay, tone and reverb, with an analog dry path), built on the ESP32 Audio Kit.

This is the first playable version of the device. It goes to music tests now: the sound and the controls are still being tuned by ear, and the hardware (the analog board and the codec level) is not finished, so expect changes.

## License

VocalFxBox is available under the [MIT License](LICENSE).

## Building and testing

The project uses [PlatformIO](https://platformio.org/). `make` lists the shortcuts:

- `make build`: the device firmware; `make pot-check`, `make upload-pot-check`, `make monitor`: the potentiometer check.
- `make upload-codec-check`, `make codec-check`: the codec path check on the box, through a USB mixer. Before any test on the hardware, read [docs/hardware-testing.md](docs/hardware-testing.md): the connections are physical, so check the USB devices and the whole signal path before every series.
- `make test`: the native tests; `make check`: every test and build, with a short summary; `make bench`: the host performance check.
- `make renders`: every example scenario in `tools/render/examples/` to `renders/<name>.wav` and `.svg` (overwriting earlier ones); `make render SCENARIO=<name> [TARGET=<target>]` for one.
