#!/usr/bin/env bash
# The service and the module on the PC, with a made-up console (tests/test.py). Needs Docker.
set -euo pipefail
export MSYS_NO_PATHCONV=1
cd "$(dirname "$0")"
root="$(pwd -W 2>/dev/null || pwd)"
docker build -q --platform linux/amd64 -t veyra-manager-test - < tests/Dockerfile >/dev/null
mkdir -p out/pc
docker run --rm --platform linux/amd64 -v "$root:/a:ro" -v "$root/out/pc:/pc" veyra-manager-test bash -euo pipefail -c '
  cp -rp /a/servico /a/tests /tmp/ && cd /tmp/servico && . ./std.sh
  for f in $moved; do clang++-18 $cxx -c terceiros/$f.cpp -o /tmp/pc-$f.o; done
  clang-18 -std=gnu11 -D_GNU_SOURCE -DVERSION=\"V1\" -g -O1 -Wall -Wextra -Werror -fno-pie -no-pie -mcx16 -Wno-unused-function -Iterceiros modulo_test.c /tmp/pc-*.o -o /tmp/modulo
  /tmp/modulo   # (on a line of its own: after "&&" a failed build would go unnoticed)
  test /pc/sqlite.o -nt terceiros/sqlite3.c || clang-18 $sqlite -c terceiros/sqlite3.c -o /pc/sqlite.o
  mkdir -p /tmp/app/sce_sys /tmp/app/assets && head -c 300000 /dev/urandom > /tmp/app/eboot.bin && echo {} > /tmp/app/sce_sys/param.json && echo x > /tmp/app/assets/logo.png
  python3 pack.py /tmp/app /tmp/app.bin && size=$(od -An -tu4 -N4 /tmp/app.bin | tr -d " ") && echo module > /tmp/module.elf
  clang-18 -std=gnu11 -D_GNU_SOURCE -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -w -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_STDIO -c terceiros/miniz.c -o /tmp/miniz.o
  clang-18 -std=gnu11 -D_GNU_SOURCE -g -O1 -fsanitize=address,undefined -Wall -Wextra -Werror -I../tests -I. \
    "-DWORK=\"/tmp/t/work\"" "-DDATA=\"/tmp/t/data\"" "-DUSERS_AT=\"/tmp/t/home\"" "-DFACES_AT=\"/tmp/t/faces\"" "-DMARK=\"/tmp/t/mark\"" "-DFAKE=\"/tmp/t/fake\"" "-DSAVES_AT=\"/tmp/t/user\"" "-DLISTS_AT=\"/tmp/t/listas\"" "-DAPPS_DB=\"/tmp/t/app.db\"" "-DICONS_AT=\"/tmp/t/capas\"" "-DICONS_AT_2=\"/tmp/t/capas2\"" "-DSAVE_WORK=\"/tmp/t/work/saves\"" "-DKLOG=\"/tmp/t/fake/klog\"" -DSETTLE=2 -DCLOSED=1 -DEARLY=3 \
    "-DVERSION=\"V1\"" "-DMODULE_FILE=\"/tmp/module.elf\"" "-DAPP_DATA=\"/tmp/app.bin\"" -DAPP_SIZE=$size \
    servico.c saves.c foto.c instalar.c inflate.c /tmp/miniz.o /pc/sqlite.o -lpthread -lm -o /pc/servico-pc & first=$!
  # and one that runs anywhere, for shots.sh
  clang-18 -std=gnu11 -D_GNU_SOURCE -O1 -static -w -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_STDIO -I../tests -I. \
    "-DWORK=\"/tmp/t/work\"" "-DDATA=\"/tmp/t/data\"" "-DUSERS_AT=\"/tmp/t/home\"" "-DFACES_AT=\"/tmp/t/faces\"" "-DMARK=\"/tmp/t/mark\"" "-DFAKE=\"/tmp/t/fake\"" "-DSAVES_AT=\"/tmp/t/user\"" "-DLISTS_AT=\"/tmp/t/listas\"" "-DAPPS_DB=\"/tmp/t/app.db\"" "-DICONS_AT=\"/tmp/t/capas\"" "-DICONS_AT_2=\"/tmp/t/capas2\"" "-DSAVE_WORK=\"/tmp/t/work/saves\"" "-DKLOG=\"/tmp/t/fake/klog\"" -DSETTLE=2 -DEARLY=3 -DCLOSED=1 \
    "-DVERSION=\"V1\"" "-DMODULE_FILE=\"/tmp/module.elf\"" "-DAPP_DATA=\"/tmp/app.bin\"" -DAPP_SIZE=$size \
    servico.c saves.c foto.c instalar.c inflate.c terceiros/miniz.c /pc/sqlite.o -lpthread -lm -o /pc/servico-shots
  wait $first
  rm -rf /pc/app && cp -r /tmp/app /pc/app'
# The parts at once, each on a made-up console of its own.
parts=(fotos ruins nomes saves usb trofeus escolhas tela) bad=0 pids=()
(( $# )) && parts=("$@")   # (only some of them)
for part in "${parts[@]}"; do
  docker run --rm --platform linux/amd64 -v "$root/tests:/tests:ro" -v "$root/out/pc:/pc:ro" veyra-manager-test python3 /tests/test.py /pc/servico-pc /pc/app "$part" > "out/pc/$part.txt" 2>&1 &
  pids+=($!)
done
for pid in "${pids[@]}"; do wait "$pid" || bad=1; done
for part in "${parts[@]}"; do echo "== $part"; cat "out/pc/$part.txt"; done
exit "$bad"
