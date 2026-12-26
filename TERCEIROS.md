# Código e material de terceiros

O Veyra Manager é GPL-3.0-or-later. Ele leva, no código ou no arquivo pronto, partes destes projetos:

| O quê | De onde | Licença |
|---|---|---|
| Interface, sons, `libc.prx` e base do app | [ps5-homebrew-ui](https://github.com/BlackBearRevived/ps5-homebrew-ui), (c) 2026 BlackBearReloaded, com o [ps5-opengl](https://github.com/BlackBearRevived/ps5-opengl) (Mesa, MIT) e o que está no [THIRD_PARTY_NOTICES](https://github.com/BlackBearRevived/ps5-homebrew-ui/blob/a8a6346ff37b9da06a9945e7c2237dd2a6ed6c40/THIRD_PARTY_NOTICES.md) dele | GPL-3.0-or-later |
| `src/themes/`, `servico/inflate.c` e parte de `src/main.cpp` | [PS5 Themes](https://github.com/Blaze414/ps5-theme), do Blaze414 | GPL-3.0-or-later |
| `servico/terceiros/elfldr.c`, `pt.c` | (c) 2024 John Törnblom, pelo [AniketosHEN](https://github.com/xS3Cx/AniketosHEN) | GPL-3.0-or-later |
| `servico/terceiros/hotpatch.cpp`, `x64_relocator.cpp` | (c) 2026 OnionHEN, pelo [AniketosHEN](https://github.com/xS3Cx/AniketosHEN) | GPL-3.0 |
| `servico/terceiros/hde64.cpp` e `table64.h` | Hacker Disassembler Engine 64, (c) 2008-2009 Vyacheslav Patkov | BSD de 2 cláusulas, abaixo |
| `servico/terceiros/sqlite3.c` | [SQLite](https://sqlite.org/) | Domínio público |
| `servico/terceiros/miniz.c` | [miniz](https://github.com/richgel999/miniz), RAD Game Tools, Valve, Rich Geldreich e Tenacious Software | MIT, no arquivo |
| `servico/terceiros/stb_image.h` | [stb](https://github.com/nothings/stb), Sean Barrett | MIT ou domínio público, em `stb-LICENSE.txt` |
| `src/qr/` | [QR Code generator](https://www.nayuki.io/page/qr-code-generator-library), Project Nayuki | MIT, no arquivo |
| Fonte Inter | [Inter](https://github.com/rsms/inter), (c) 2016 The Inter Project Authors | SIL OFL 1.1 |
| Início e bibliotecas dos programas | [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk), ps5-payload-dev | GPL-3.0, com exceções descritas nele |

Também foram estudados, para saber como o console funciona: [LiveShell](https://github.com/ZiZc3/LiveShell),
[ZhiThemes](https://github.com/itsRealZhi/ZhiThemes), [garlic-savemgr](https://github.com/earthonion/garlic-savemgr),
[ps5upload](https://github.com/phantomptr/ps5upload) e [offact](https://github.com/ps5-payload-dev/offact), todos GPL-3.0. Os
comentários no código dizem o que veio de cada um.

## Hacker Disassembler Engine 64

```
Hacker Disassembler Engine 64 C
Copyright (c) 2008-2009, Vyacheslav Patkov.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

 1. Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
 2. Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE REGENTS OR
CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```
