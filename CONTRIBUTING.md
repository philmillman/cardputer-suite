# Contributing

Thanks for wanting to help. Bug reports, device charts and fixes are all welcome.

## Reporting a bug

Open an issue with the Bug report form. It asks for the firmware and its version (on its
System page), what you did, what happened and what you expected. A photo of the screen helps. After a crash, the next
start-up shows where it happened along the bottom of the splash; a photo of that, or the
serial output from a build with logs (`app`, `sistra`, `clack` or `cards-diag`), says the most.

## Making a change

1. Fork the repo and make a branch.
2. Change the code. The components under `firmware/components/` have no hardware in them, so
   most changes can be built and tried on a desktop; README.md, "On a desktop", has how.
3. Run the tests, which CI runs on every pull request too:

   ```bash
   make -C host test
   ```

   ```bash
   node --test "web/tests/*.test.mjs"
   ```

4. If a screen changed, `make -C host ui` draws every screen as a PNG in `host/out/ui/`, to
   check it and to add to the pull request.
5. If you can, build the firmware with PlatformIO and try it on a Cardputer-ADV (README.md,
   "Building"). Say in the pull request whether you did, and on which firmware.
6. Open a pull request saying what it changes and why.

New source files need a clean firmware build (`pio run -e <build> -t clean`) before the link
picks them up.

## Device charts

LFO mode reads CC charts in the [pencilresearch/midi](https://github.com/pencilresearch/midi)
format. A chart for a device that isn't there is best sent to pencilresearch/midi, so
everyone gets it; the SD card page can then copy it. Charts and setups here, in `midi/`, are
CC BY-SA 4.0, so a chart you add here is shared under that licence too.

## Licence

By sending a pull request you agree that your contribution is under the repo's
[MIT License](LICENSE), or for `midi/`, CC BY-SA 4.0.
