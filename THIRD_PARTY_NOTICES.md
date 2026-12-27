# Third-party notices

petelib and games made with it contain work by other people. Keep this file with
petelib, and include it with every game you publish. `petelib_add_game` puts a copy beside
the program when you build a game to ship.

All of these licences allow commercial use. petelib's own licence is in `LICENSE`.

| Part | Used for | Licence |
|---|---|---|
| puff 2.3, changed | Compressed Aseprite files, in petelib | zlib |
| cereal 1.3, rewritten in C | Structs as binary, JSON and XML, in petelib | BSD 3-Clause |
| raylib 6.2 | Window, drawing, input, sound | zlib |
| GLFW 3.5.1 | Window and input, in raylib | zlib |
| glad, cgltf, jsmn, m3d, par_shapes, qoi, qoa, tinyobj_loader_c, vox_loader | OpenGL and file formats, in raylib | MIT |
| dirent | Folders on Windows, in raylib | see below |
| miniaudio, dr_wav, dr_mp3, dr_flac, stb_image, stb_image_resize2, stb_image_write, stb_perlin, stb_rect_pack, stb_truetype, stb_vorbis, sinfl, sdefl | Sound and pictures, in raylib | Public domain (chosen where there is a choice) |
| jar_xm, jar_mod | Module music, in raylib | WTFPL 2 |

Two well-known methods were written from their public descriptions: SplitMix64 (Sebastiano
Vigna, public domain) and CRC-32. The Aseprite reader follows the
[published file format](https://github.com/aseprite/aseprite/blob/main/docs/ase-file-specs.md).

This list describes raylib 6.2 with its usual settings. raylib 5.5 contains the same parts,
except that it has GLFW 3.4, and msf_gif (public domain). Check the list again when you
use another version, change raylib's settings or add libraries of your own.

## puff

petelib's `petelib_aseprite.c` contains a changed version of Mark Adler's puff.

```text
Copyright (C) 2002-2013 Mark Adler, all rights reserved
version 2.3, 21 Jan 2013

This software is provided 'as-is', without any express or implied
warranty.  In no event will the author be held liable for any damages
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

Mark Adler    madler@alumni.caltech.edu
```

## cereal

petelib's `petelib_archive_api.c`, `petelib_archive_text.c` and `petelib_archive_raylib.c`
are based on a C version of the C++ library cereal. This text must come with every game,
also when it ships without source code.

```text
BSD 3-Clause License

Copyright (c) 2014, Randolph Voorhies, Shane Grant (cereal)
Copyright (c) 2026, the cereal C99 port contributors
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the copyright holder nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## raylib

```text
Copyright (c) 2013-2026 Ramon Santamaria (@raysan5)

This software is provided "as-is", without any express or implied warranty. In no event
will the authors be held liable for any damages arising from the use of this software.

Permission is granted to anyone to use this software for any purpose, including commercial
applications, and to alter it and redistribute it freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not claim that you
  wrote the original software. If you use this software in a product, an acknowledgment
  in the product documentation would be appreciated but is not required.

  2. Altered source versions must be plainly marked as such, and must not be misrepresented
  as being the original software.

  3. This notice may not be removed or altered from any source distribution.
```

## GLFW

```text
Copyright (c) 2002-2006 Marcus Geelnard

Copyright (c) 2006-2019 Camilla Löwy

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would
   be appreciated but is not required.

2. Altered source versions must be plainly marked as such, and must not
   be misrepresented as being the original software.

3. This notice may not be removed or altered from any source
   distribution.
```

## Parts of raylib under the MIT licence

```text
glad:              Copyright (c) 2008-2018 The Khronos Group Inc.
cgltf:             Copyright (c) 2018-2021 Johannes Kuhlmann
jsmn:              Copyright (c) 2010 Serge A. Zaitsev
m3d:               Copyright (C) 2020 bzt (bztsrc@gitlab)
par_shapes:        Copyright (c) 2019 Philip Rideout
qoi:               Copyright (c) 2021, Dominic Szablewski - https://phoboslab.org
qoa:               Copyright (c) 2023, Dominic Szablewski - https://phoboslab.org
tinyobj_loader_c:  Copyright (c) 2016 - 2019 Syoyo Fujita and many contributors.
vox_loader:        Copyright (c) 2021 Johann Nadalutti.

Permission is hereby granted, free of charge, to any person
obtaining a copy of this software and associated documentation
files (the "Software"), to deal in the Software without
restriction, including without limitation the rights to use, copy,
modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
DEALINGS IN THE SOFTWARE.
```

## dirent

```text
Copyright Kevlin Henney, 1997, 2003. All rights reserved.

Permission to use, copy, modify, and distribute this software and its
documentation for any purpose is hereby granted without fee, provided
that this copyright and permissions notice appear in all copies and
derivatives.

This software is supplied "as is" without express or implied warranty.
```
