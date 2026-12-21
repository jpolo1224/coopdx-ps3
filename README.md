# coopdx-ps3

Work toward sm64coopdx on PS3. Step one: a CoopNet lobby-list test (`source/main.cpp`) that
connects to the public CoopNet server and lists the open lobbies, built with PSL1GHT.

- `ps3/compat/`: the POSIX pieces PSL1GHT lacks (pthreads on lv2, getaddrinfo, fcntl/ioctl on sockets).
- `ps3/cn_wire.hpp`: CoopNet's packets byte-swapped so a big-endian PS3 speaks the same wire format as PCs.
- `tools/prepare.py`: lays out pinned libjuice and CoopNet sources with the few edits they need.

CoopNet is by djoslin0 and the coop-deluxe team (AGPL-3.0); libjuice is by Paul-Louis Ageneau (MPL-2.0).
