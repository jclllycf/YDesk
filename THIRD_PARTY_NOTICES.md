# Third-Party Notices

**Your Desk (YDesk)** incorporates, adapts, or optionally distributes components from the following open-source projects. Each component remains subject to its respective license terms.

---

## 1. Liquid Glass Studio

- **Used in:** `native/ydesk/src/glass_studio.h`, `modules/control-center/engine-frozen-2026-11-15/glass_studio.h`
- **Description:** HLSL port of the main optical glass shader (`fragment-main.glsl`, `lib/sdf.glsl`, `lib/math.glsl`, `lib/color.glsl`) and preset schema.
- **Source:** https://github.com/iyinchao/liquid-glass-studio
- **License:** MIT License

```text
MIT License

Copyright (c) 2024 Charles Yin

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

---

## 2. GLSL-Color-Functions

- **Used in:** `glass_studio.h` (sRGB / Lab / LCH color-space conversions via Liquid Glass Studio)
- **Source:** https://github.com/Rachmanin0xFF/GLSL-Color-Functions
- **License:** MIT License

```text
MIT License

Copyright (c) 2022 Adam Lastowka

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

---

## 3. Windows 11 Notification Center Styler

- **Used in:** `modules/control-center/` (`ydesk-control-center.dll`, Win+A Quick Settings & Win+N Notification Center visual adapter)
- **Author:** Michael Maltsev (m417z)
- **Source:** https://github.com/ramensoftware/windhawk-mods
- **License:** GNU General Public License v3.0 (GPL-3.0)
- **Notes:** Complete modified source code and standalone build script are provided in `modules/control-center/` and `scripts/ControlCenter/Build-ControlCenterStandalone.ps1`. See `modules/control-center/upstream/UPSTREAM.md`.

---

## 4. Microsoft PowerToys

- **Used in:** Optional Component 2 (`YDesk-PowerToys-v1.0.2.zip` — curated PowerToys modules hosted via `ydesk-pt-host.exe` / `ydesk-pkg.exe`, plus native `awake_module.h` behavior reference)
- **Source:** https://github.com/microsoft/PowerToys
- **License:** MIT License

```text
MIT License

Copyright (c) Microsoft Corporation. All rights reserved.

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

Bundled PowerToys modules also carry their original Microsoft-signed runtime binaries and third-party dependencies (including .NET, Windows App SDK, Win2D, CommunityToolkit, Monaco Editor, and others) as documented in upstream PowerToys `NOTICE.md`.

---

## 5. MinHook — Minimalistic x86/x64 API Hooking Library

- **Used in:** `native/inject/third_party/minhook/` (used by optional Component 3 `Modules/Inject` and shell visual hooks)
- **Source:** https://github.com/TsudaKageyu/minhook
- **License:** BSD 2-Clause License (see `native/inject/third_party/minhook/LICENSE.txt`)

```text
Copyright (C) 2009-2017 Tsuda Kageyu.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

 1. Redistributions of source code must retain the above copyright notice,
    this list of conditions and the following disclaimer.
 2. Redistributions in binary form must reproduce the above copyright notice,
    this list of conditions and the following disclaimer in the documentation
    and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```

---

## 6. LLVM / libc++ / libunwind & MinGW-w64 Runtime

- **Used in:** Statically linked C++ standard library and runtime inside native Windows executables built with `llvm-mingw`.
- **Source:** https://github.com/llvm/llvm-project and https://github.com/mstorsjo/llvm-mingw
- **Licenses:**
  - LLVM Project (`libc++`, `libc++abi`, `libunwind`): Apache License v2.0 with LLVM Exceptions (`Apache-2.0 WITH LLVM-exception`)
  - MinGW-w64 runtime headers & libraries: Zope Public License (ZPL) 2.1 / Public Domain / MIT-style permissive notices.
