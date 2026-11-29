# Reference renders

The 40 views of [experiment/e9p27](../../e9p27), rendered with the renderer
of this folder: the same command lines, with `./client servers=...` in place
of `./shpbr`. 1600 x 900 pixels, 4 rays per pixel.

| | |
| --- | --- |
| `001.png` ... `040.png` | the renders, as the client wrote them (uncompressed PNG, 4,321,293 bytes each) |
| `params.txt` | the command line of each. `servers=127.0.0.1` stands for whatever servers are used: they do not change the picture |
| `sha256sums.txt` | the SHA-256 of each file |

## What they are for

The renderer is made so that the same command line gives the same file on
every machine, whichever servers render it. These are therefore reference
files in the strict sense: a correct build, on any system, must reproduce
each of them byte for byte. To check a build, start a server
(`./server`), then in an empty folder:

```shell
CLIENT=/path/to/client                         # the client of the build to check
REF=/path/to/experiment/n1k12/ref_renders
sed -n 's|^\./client servers=127.0.0.1 ||p' "$REF/params.txt" | while read -r arguments; do
  "$CLIENT" servers=127.0.0.1 $arguments
done
sha256sum -c "$REF/sha256sums.txt"
```

That renders all 40, which takes a few hours; for a first answer one line of
`params.txt` is enough (`sha256sum -c --ignore-missing`). A server that
calculates differently is already refused by the client, by its
fingerprint; these files are the same test on real pictures.

## How they were made

On 2026-11-27, on one machine: Linux Mint 22.3, g++ 13.3.0, an AMD Ryzen 5
5600 (12 threads). The programs were `mb4d_client` and `mb4d_server` as the
repository's CMake build makes them (`-O3 -ffp-contract=off`), fingerprint
`1e296fac48e88a0b`; one server on the same machine with all its threads.

Every one of the 40 client logs has that fingerprint and no warning. The set
took 2 h 37 min, between 1 min 55 s (022) and 7 min 40 s (020) an image, on
a machine that was busy with other tests at the same time.

Two images were made a second time: 032 through the application
(`mb4d_gui`, "Paste" and "Render"), and 022 from the command line with the
machine to itself (1 min 53 s). Both are the same files as in the set.

**They were made on one machine and reproduced on two more.** That another
machine produces the same 40 files is what the renderer promises and what
its tests check on small scenes (`../TESTING.md`). For these 40 it was shown
on 2026-11-28: Windows 11, Visual C++ (MSVC 19.52), an Intel Core i7-8550U,
one server on the same machine, 12 h 39 min. Each file came out as the one
stored here: the same SHA-256, no differing byte, no differing pixel
(`building_windows.md` in the repository's root, section 8). That check
changed two lines of `samemath.h` so that Visual C++ compiles it; with the
changed header the Linux machine rendered the 40 again the same day, in
2 h 31 min 42 s with no test running next to it, and they are the same
files once more (`dev-sessions/008`, section 8). On 2026-11-29 a Mac
followed, and with it the first ARM processor: macOS 27.2, Apple clang 21.0,
an Apple M3 Pro (12 threads), one server on the same machine, 1 h 59 min 49 s.
The same 40 files again (`building_macos.md` in the repository's root,
section 6; on a Mac the last line of the check above is `shasum -a 256 -c`).
Still to be shown: one image shared by servers of different systems.

## Compared with the pictures of e9p27

They are not the same files as the renders of
[experiment/e9p27](../../e9p27), and are not meant to be: the old renderer
was built with "fast math" for the processor it ran on, this one has a maths
library of its own so that all machines agree (`../README.md`, "The same
pixels on every machine").

Each new file differs from the old one of the same number in 1,919 (007) to
425,512 (012) of its 1,440,000 pixels, 4.6 % on average. Side by side, old
and new show the same picture; the differing pixels are in the finely
grained parts of the fractal, where a ray just touches the surface and the
last digit of the arithmetic decides.
