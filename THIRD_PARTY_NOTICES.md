# Third-Party Notices

This repository's own source code is licensed under the MIT License; see [LICENSE](LICENSE).

## Light Blind - Tactical Dazzle (LBTD)

The optional extra visual shield light columns added in 1.4.0 are implemented in `src/Plugin.cpp`. That implementation adapts helper functions and visual-effect logic from **Light Blind - Tactical Dazzle**, in particular `src/lasers/Lights.cpp` and `src/Plugin.cpp`:

- the tactical-light aim tilt, flicker/wobble and per-trooper phase;
- glow visibility/fade and cone geometry, sizing and alpha;
- the color-preset to RGB mapping;
- the runtime local sprite creation, entity-pool liveness check, sprite transform/color/size updates, light disabling, and cleanup patterns.

At runtime the extra columns reuse LBTD's `dk2ml_vlasers_glow` and `dk2ml_vlasers_cone` entity templates. Those templates, their textures and the rest of LBTD are not redistributed in this repository.

LBTD is distributed under the MIT License:

```text
MIT License

Copyright (c) 2026 era
Copyright (c) 2026 GYXS (孤影)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

Projects:

- Light Blind - Tactical Dazzle (GYXS): <https://github.com/fastwalkergy/dk2-LightBlind>
- Original project, era's Lights and Lasers (era / gabrweu): <https://github.com/gabrweu/doorkickers-visible-lasers>

## dk2ml SDK headers

The vendored `dk2ml/` headers are covered by their own license; see `dk2ml/LICENSE`. They are not part of the code adapted from LBTD.
