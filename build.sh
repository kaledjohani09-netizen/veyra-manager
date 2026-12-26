#!/usr/bin/env bash
# out/VeyraManager.elf: the service, with the app and the home screen's module inside. For an ELF loader on port 9021.
# Needs Docker; the first time takes a while (it brings ps5-homebrew-ui and the PS5 toolkits). The app is built as PS5 Themes'
# Themes App by Blaze414 is (its app/build.sh). test.sh and shots.sh check it on the PC.
set -euo pipefail
export MSYS_NO_PATHCONV=1   # (Git Bash on Windows rewrites paths otherwise)
cd "$(dirname "$0")"
here="$(pwd -W 2>/dev/null || pwd)"
title=PPSA97243   # (servico/instalar.h has it too)
mkdir -p out
docker build --platform linux/amd64 -t veyra-manager-app - < docker/app.Dockerfile
docker build --platform linux/amd64 -t veyra-manager-servico - < docker/servico.Dockerfile
docker run --rm --platform linux/amd64 -e KIT_COMMIT=a8a6346ff37b9da06a9945e7c2237dd2a6ed6c40 -e TITLE="$title" \
  -v veyra-manager-kit:/kit -v veyra-manager-ccache:/root/.cache/ccache \
  -v "$here/out:/out" -v "$here/src:/app:ro" -v "$here/assets:/assets:ro" -v "$here/LICENSE:/LICENSE:ro" \
  veyra-manager-app bash -euo pipefail -c '
    test -d /kit/hui/.git || git clone -q https://github.com/BlackBearRevived/ps5-homebrew-ui /kit/hui
    cd /kit/hui
    git checkout -q --force "$KIT_COMMIT" && git clean -qfdx -e .deps
    cp /app/main.cpp src/main.cpp && cp -r /app/themes /app/screen /app/manager /app/qr src/
    # The kit'"'"'s own 64 MiB is short for a page of pictures being decoded.
    sed -i "s/#define HUI_HEAP_SIZE ([0-9]*u \* 1024u \* 1024u)/#define HUI_HEAP_SIZE (128u * 1024u * 1024u)/" src/runtime/app_heap.c
    grep -q "(128u \* 1024u" src/runtime/app_heap.c
    # One sound set and two fonts; not the kit'"'"'s songs or showcase artwork.
    find assets -mindepth 1 -maxdepth 1 ! -name fonts ! -name audio -exec rm -rf {} +
    rm -rf assets/audio/music && find assets/audio/sfx -mindepth 1 -maxdepth 1 ! -name glass -exec rm -rf {} +
    find assets/fonts -type f ! -name "inter-regular.huifont" ! -name "inter-semibold.huifont" ! -name "Inter-LICENSE.txt" -delete
    clang++ -std=c++20 -O2 -w tools/font-baker/bake_font.cpp -o /tmp/bake_font
    /tmp/bake_font third_party/fonts/Inter-Regular.ttf assets/fonts/inter-regular.huifont 56 8 2048 european >/dev/null
    /tmp/bake_font third_party/fonts/Inter-SemiBold.ttf assets/fonts/inter-semibold.huifont 56 8 2048 european >/dev/null
    rm -f sce_sys/*-source.png sce_sys/pic0.dds sce_sys/pic1.dds sce_sys/snd0.at9
    cp /assets/icon0.png sce_sys/icon0.png
    cp /assets/logo.png assets/logo.png && cp -r /assets/icons assets/icons && mkdir -p assets/licenses && cp /LICENSE assets/licenses/GPL-3.0.txt
    TITLE_ID="$TITLE" APP_NAME="Veyra Manager" CONTENT_SUFFIX=VEYRAMANAGER0000 APP_CATEGORY=media make init
    # Memory set aside for a game, which this app never asks for (no sceKernel*Amm* call): a media app has far less.
    python3 -c "import json; p=\"sce_sys/param.json\"; d=json.load(open(p)); d.pop(\"amm\"); d.pop(\"kernel\"); json.dump(d, open(p, \"w\"), indent=2)"
    make deps
    make app
    cp /assets/pic1.dds "dist/$TITLE/sce_sys/pic1.dds"   # (assets/abertura.py; after the kit, which takes it only with a pic0.dds)
    rm -rf "/out/$TITLE" && cp -r "dist/$TITLE" "/out/$TITLE"
  '
docker run --rm --platform linux/amd64 -v "$here:/a:ro" -v "$here/out:/out" -e TITLE="$title" veyra-manager-servico bash -euo pipefail -c '
  cp -rp /a/servico /tmp/servico && cd /tmp/servico && . ./std.sh
  python3 pack.py "/out/$TITLE" /tmp/app.bin && size=$(od -An -tu4 -N4 /tmp/app.bin | tr -d " ")
  # What tells a module of another version, still in the home screen, from this one.
  version=$(cat modulo.c entrada.h terceiros/*.cpp | sha256sum | cut -c1-8)
  P=$PS5_PAYLOAD_SDK/bin
  ps5="-march=znver2 -fPIC -ffunction-sections -fdata-sections" c="-std=gnu11 -O2 -Wall -Wextra -Werror"
  for f in $moved; do $P/prospero-clang++ $ps5 $cxx -c terceiros/$f.cpp -o /tmp/$f.o; done
  $P/prospero-clang $ps5 $c "-DVERSION=\"$version\"" -Iterceiros modulo.c /tmp/hde64.o /tmp/hotpatch.o /tmp/x64_relocator.o -Wl,--gc-sections -o /tmp/modulo.elf
  $P/prospero-strip --strip-debug /tmp/modulo.elf
  test "$(grep -c "VEYRA-MODULO-01" -a /tmp/modulo.elf)" = 1
  for f in elfldr pt; do $P/prospero-clang $ps5 -std=gnu11 -O2 -w -Iterceiros -c terceiros/$f.c -o /tmp/$f.o; done
  $P/prospero-clang $ps5 -std=gnu11 -O2 -w -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_STDIO -c terceiros/miniz.c -o /tmp/miniz.o
  # (kept between builds: it takes a while)
  test /out/sqlite-ps5.o -nt terceiros/sqlite3.c || $P/prospero-clang $ps5 $sqlite -c terceiros/sqlite3.c -o /out/sqlite-ps5.o
  $P/prospero-clang $ps5 $c "-DVERSION=\"$version\"" "-DMODULE_FILE=\"/tmp/modulo.elf\"" "-DAPP_DATA=\"/tmp/app.bin\"" -DAPP_SIZE=$size \
    -Iterceiros -I. servico.c saves.c foto.c instalar.c inflate.c /tmp/elfldr.o /tmp/pt.o /tmp/miniz.o /out/sqlite-ps5.o -Wl,--gc-sections -lSceUserService -lSceSystemService -lSceRegMgr -lSceFsInternalForVsh -o /tmp/VeyraManager.elf
  $P/prospero-strip --strip-debug /tmp/VeyraManager.elf
  for f in modulo VeyraManager; do
    echo "== $f"; llvm-nm-18 -D --undefined-only /tmp/$f.elf | sed "s/.* //" | sort > /tmp/$f.txt; tr "\n" " " < /tmp/$f.txt; echo
    llvm-readelf-18 -d /tmp/$f.elf | grep NEEDED
  done
  # Each from the console s own libraries (see instalar.c).
  ! grep -qE "\"(amm|kernel)\"" "/out/$TITLE/sce_sys/param.json" && grep -q "\"applicationCategoryType\": 65536" "/out/$TITLE/sce_sys/param.json" && grep -q "define TITLE \"$TITLE\"" instalar.h || { echo "param.json or the title is not the one meant"; exit 1; }
  for f in open write mkdir chmod fchmod fsync rename unlink rmdir stat ftruncate; do grep -qx "$f" /tmp/VeyraManager.txt || { echo "$f is not from the console"; exit 1; }; done
  cp /tmp/VeyraManager.elf /out/VeyraManager.elf && echo "version $version" && ls -l /out/VeyraManager.elf'
