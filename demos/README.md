# Demo projects

What the SD card page's "Copy the demo" buttons put on a card, laid out as on the card.

| On the card | What it is |
|---|---|
| `baymud/projects/Bay Mud demo.mud` | A song for Bay Mud's Sequencer, on the internal synth: Round Bass, a Solina Dust pad and Bell Tine arpeggios with an echo, D minor at 92 BPM. Open it on Project with Open from SD card |
| `sistra/projects/demo.sis` | A swung beat for Sistra Cardputer at 96 BPM, with kantele phrases pitched by step locks, a bell, and NASA's recording of Saturn's radio emissions looping under it. Open it on Project with Open |
| `samples/demo/` | The Sistra demo's eight samples, 15 seconds in all, 16-bit mono at 32kHz, and `CREDITS.txt` |

Every sample is cut from a public domain or CC0 recording on Wikimedia Commons;
`samples/demo/CREDITS.txt` names each one, its author, licence and the cut.

Both projects are made in code by `host/tools/make_demos.cpp`, with the firmwares' own
encoders, so they open in the firmware they were made with. From `host/`:

```bash
python3 -I tools/make_demo_samples.py   # the samples: downloads, checks, cuts and converts
make demos                              # both projects, and renders of them in host/out
```

`make test` checks that both still open, and that the Sistra demo's samples are here.
