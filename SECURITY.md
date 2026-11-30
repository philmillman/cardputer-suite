# Security

To report a security problem, use GitHub's private reporting: **Report a vulnerability** on
this repo's Security tab. Please don't open a public issue for it.

The parts most worth a look are the ones that read outside input: Workshop Cardputer's WiFi
and HTTPS downloads, and the firmware files it writes to a card; the USB MIDI host; the
files each firmware reads off the SD card; and the web flasher and SD card page.

There's one maintainer and fixes go in the next release; the changelog at
[cardputer.philmill.dev/changes](https://cardputer.philmill.dev/changes/) says which.
