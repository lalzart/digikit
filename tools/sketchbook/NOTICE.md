# Sketchbook and Capicola sources

The Digitakt II renderer in `renderer/` comes from [hy3na-k1ng’s dt2-capicola](https://github.com/hy3na-k1ng/dt2-capicola). It includes the C99 port of [Capicola by Heavylight Industries](https://github.com/heavylight-industries/capicola), whose keyframe engine is described in [Keyframe Time Stretching via Extrema Sampling](https://github.com/heavylight-industries/dafx26-paper). The source archive used for this port had SHA-256 `87bb2b073dae7253d7694198eced9a63ea4313373eb5ac1573902560cf19ad23`. See the [included AGPL license](renderer/LICENSE) and original notices in the source files.

Changes for this distribution on 2026-12-20 include the selected STRETCH build profile, DSP memory layout and status reporting, Python build helpers and a Digitakt II OS 1.17 adaptation of the STRETCH controls from `firmware/build_cap.py` in `stretch.py`. The other machines retain their original renderers.

The source in `capicola/` and the composition logic come from the downstream DT2 Machine Lab project. They connect the renderer to [DigiKit](https://github.com/ElekLabs/digikit) through the Core host, live gain adapter, service and content module. See DigiKit’s [license](../../LICENSE) and [notices](../../NOTICE). The build uses the public [Selache tools](https://github.com/js216/selache) at the revision pinned in `toolchains.py`.

Elektron’s stock OS and locally generated firmware are separate from these sources. Supply your own original file.
