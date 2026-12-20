# Sketchbook

Sketchbook gives a Digitakt II track two ways to use a recording. A track can follow a buffer and pick up each new take on its next trigger. Freezing lets the track keep the take you liked while you record over the same buffer.

This experimental port targets Digitakt II OS 1.17. It has four live buffers and up to sixteen frozen takes, subject to available RAM. Both are temporary. **Powering off loses the recordings.** This branch leaves project recall, the combined installer and Capicola integration out of the default workflow.

## Try the workflow

1. Tap **SONG** to open Sketchbook. Choose **BUF 1** with encoder **A** and select **MAIN** as the source. Set **F** to **NOW**.
2. Play a pattern and press **FUNC + SONG**. Wait for **READY**.
3. Press and release **YES**, then tap a **TRIG** to assign the buffer to a spare audio track. This replaces its sample selection. Assign a second track the same way.
4. In Sketchbook, hold **SONG** and tap the first track’s **TRIG** to freeze its take. Record into **BUF 1** again. On their next triggers the first track keeps the original and the second plays the replacement.

On the normal track screen, **TRK + SONG** freezes the take the active track follows. It works even if a different buffer is highlighted in Sketchbook.

## Build and review

This is a development branch for the 0.20.0 Core source tree. The module requires the matching recorder and tool view from this branch. The runtime version alone does not guarantee those imports are available. Keep using the release branch for an existing installation.

With DigiKit’s build prerequisites installed, run these checks from the repository root. The last command expects your own stock OS 1.17 file.

```sh
patchkit --root . gen --check
patchkit --root . catalog-check
patchkit --root . build --tree runtime
patchkit --root . build --tree services
patchkit --root . pack machine-lab/sketchbook --device dt2 -o out/sketchbook.dkm
patchkit --root . check --firmware "$STOCK" --modules core/live-samples,core/tool-view
```

The controller and its host tests live here. The recorder manages buffer lifetime in [live-samples](../../../../runtime/platform/live-samples/). [Tool view](../../../../runtime/platform/tool-view/) handles panel routing. The default device selection is unchanged. The port changes shared sample-pool and DSP code, so reviewing the ordinary playback path matters even when the tool is absent.

Host tests and a successful link do not establish audio quality, device stability or safe project transitions. This port has not been qualified on hardware.
