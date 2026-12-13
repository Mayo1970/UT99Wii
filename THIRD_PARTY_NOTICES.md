# Third-Party Notices

This file lists the components in this repository, or linked into the Wii build, and their licences.

## Upstream licence status

### Unreal Tournament engine source (Epic Games)

- Files: `Source/Core`, `Source/Engine`, `Source/Render`, `Source/IpDrv`, `Source/IpServer`, `Source/UWeb`, `Source/Fire`, `Source/Audio`, `Source/Editor`, `Source/UnrealEd`, `Source/UCC`, `Source/Launch`, `Source/UnrealTournament`, and the UnrealScript `.uc` classes.
- Version: Unreal Tournament v400 (`ENGINE_VERSION 400`).
- Licence: none. The file headers state "Copyright 1997-1999 Epic Games, Inc. All Rights Reserved."
- Epic Games has not released this source under an open licence. This repository has no right to relicense it.

### ut99dc (maximqaxd)

- Source: https://github.com/maximqaxd/ut99dc
- Use: base of this port (GCC/CMake build, static linking, Unix layer, `NSDLDrv`, `NOpenGLESDrv`, Dreamcast drivers `KOSDrv`, `PVRDrv`, `AICADrv`, and `DCUtil`).
- Licence: none. The repository has no licence file.

### Decision

Decision (Matt, 2026-11-29): the repository is private until Matt opens it. No game data is included. This repository adds no licence of its own, because it cannot relicense the upstream code. Matt confirms the licence status before the repository goes public.

## Components

### libxmp-lite

- Files: `Source/libxmp-lite/src`, `Source/libxmp-lite/src/loaders`, `Source/libxmp-lite/include/xmp.h`, and `Source/libxmp-lite/README` (upstream source is unmodified).
- Version: 4.7.4.
- Source: https://github.com/libxmp/libxmp
- Licence: MIT.

```
Extended Module Player Lite
Copyright (C) 1996-2026 Claudio Matsuoka and Hipolito Carraro Jr

Permission is hereby granted, free of charge, to any person obtaining a
copy of this software and associated documentation files (the "Software"),
to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense,
and/or sell copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

Additional notices in upstream files:

- `Source/libxmp-lite/src/filter.c` is based on the public-domain version by Olivier Lapicque; the rewritten libxmp code in the file carries the MIT licence above.
- `Source/libxmp-lite/src/loaders/itsex.c` identifies its IT sample decompressor as public domain by Olivier Lapicque and notes buffering changes by Alice Rowan (2023–2024).
- `Source/libxmp-lite/src/md5.c` and `Source/libxmp-lite/src/md5.h` include the public-domain notice: "This code is in the public domain; do with it what you wish." The MD5 algorithm implementation credits Colin Plumb (1993) and claims no copyright.

### libwiidrc

- Files: `Source/libwiidrc/src`, `Source/libwiidrc/include/wiidrc/wiidrc.h`, and `Source/libwiidrc/LICENSE` (upstream source is unmodified).
- Version: commit 4e15620 (2017-10-28).
- Source: https://github.com/FIX94/libwiidrc
- Licence: MIT.

```
MIT License

Copyright (c) 2017 FIX94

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

### Tri Stripper

- Files: `Source/DCUtil/Inc/tri_stripper.h`, `Source/DCUtil/Inc/public_types.h`, `Source/DCUtil/Inc/detail/*`, `Source/DCUtil/Src/tri_stripper.cpp`, `Source/DCUtil/Src/connectivity_graph.cpp`, `Source/DCUtil/Src/policy.cpp`
- Licence: zlib
- Copyright: Copyright (C) 2004 Tanguy Fautré

```
Copyright (C) 2004 Tanguy Fautré.

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```

### stb_image_write

- File: `Source/DCUtil/Inc/stb_image_write.h` (v1.16)
- Licence: dual MIT / Public Domain (Unlicense), choose either
- Copyright: Copyright (c) 2017 Sean Barrett (MIT alternative)

```
ALTERNATIVE A - MIT License
Copyright (c) 2017 Sean Barrett
Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

ALTERNATIVE B - Public Domain (www.unlicense.org)
This is free and unencumbered software released into the public domain.
Anyone is free to copy, modify, publish, use, compile, sell, or distribute this
software, either in source code form or as a compiled binary, for any purpose,
commercial or non-commercial, and by any means.
```

### TargetArch.cmake

- File: `Source/cmake/TargetArch.cmake`
- Licence: BSD 2-Clause
- Copyright: Copyright (c) 2012 Petroules Corporation. All rights reserved.

```
Copyright (c) 2012 Petroules Corporation. All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

 1. Redistributions of source code must retain the above copyright notice,
    this list of conditions and the following disclaimer.
 2. Redistributions in binary form must reproduce the above copyright notice,
    this list of conditions and the following disclaimer in the documentation and/or
    other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT,
INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA,
OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY
OF SUCH DAMAGE.
```

### libogc (devkitPro)

- Source: https://github.com/devkitPro/libogc
- Use: linked into `boot.dol` for the Wii build (including the bundled `libwiikeyboard` input library; not vendored in this repository)
- Licence: zlib-style licence. See the LICENSE file in the libogc repository.

### devkitPPC toolchain (devkitPro)

- Source: https://devkitpro.org
- Use: build tool only. Not distributed with this repository.
- Licence: the GCC runtime libraries (libgcc, newlib) linked into the build fall under the GCC Runtime Library Exception and the newlib licences. See https://devkitpro.org for the toolchain licence terms.

## Files not in the repository

These files are in the local source tree but `.gitignore` keeps them out. They are proprietary prebuilt Windows libraries. The Wii build does not use them.

- `Source/Engine/Lib/s3tc.lib` (S3 texture compression)
- `Source/IpDrv/Lib/gsutils.lib` (GameSpy utilities)
