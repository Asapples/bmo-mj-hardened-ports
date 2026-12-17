# libctru GPU helpers

`gpu.c`, `shbin.c` and `shaderProgram.c` from libctru (`libctru/source/gpu`, commit 0347d0d), unchanged, under the zlib licence (`licenses/libctru-zlib.txt`).

The 3DS mods use soft-float calls while devkitPro's `libctru.a` is built for hard-float, so ImGui's GPU renderer (`backends/3ds/imgui`) compiles these three files with the mods' options instead of linking them from the library.
