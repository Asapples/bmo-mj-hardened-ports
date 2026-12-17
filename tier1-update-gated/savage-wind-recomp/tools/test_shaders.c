// Translate dumped shaders to MSL and compile them with the Metal compiler.
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../runtime/nvn/maxwell/shader.h"

static int compile_metal(const char *src_path, const char *air_path, const char *err_path) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int efd = open(err_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (efd >= 0) {
            dup2(efd, STDERR_FILENO);
            close(efd);
        }
        char *const argv[] = {"xcrun", "-sdk", "macosx", "metal", "-c", (char *)src_path, "-o", (char *)air_path, NULL};
        execvp("xcrun", argv);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
}

int main(int argc, char **argv) {
    int ok = 0, bad = 0, tfail = 0;
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (!f) { printf("%s: OPEN FAIL\n", argv[i]); tfail++; continue; }
        static uint8_t buf[0x10000];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        int stage = strstr(argv[i], "_s1_") ? STAGE_FRAGMENT : STAGE_VERTEX;
        ShaderKey key = {0};
        key.flip_y = true;
        ShaderInfo *s = maxwell_translate(buf, n, stage, &key);
        if (!s->msl) { printf("%s: TRANSLATE FAIL: %s\n", argv[i], s->error); tfail++; continue; }
        char out[512], err[520], air[520];
        snprintf(out, sizeof out, "%s.metal", argv[i]);
        snprintf(err, sizeof err, "%s.err", out);
        snprintf(air, sizeof air, "%s.air", out);
        f = fopen(out, "w");
        if (!f) { bad++; printf("%s: WRITE FAIL\n", out); continue; }
        fputs(s->msl, f);
        fclose(f);
        if (compile_metal(out, air, err) == 0) ok++;
        else { bad++; printf("%s: METAL COMPILE FAIL (see %s)\n", argv[i], err); }
        unlink(air);
    }
    printf("translated+compiled %d, compile failures %d, translation failures %d\n", ok, bad, tfail);
    return 0;
}
