// Linux system font through fontconfig (issue #155). When none of the fixed DejaVu Sans paths exists, ask fontconfig
// for a sans-serif TrueType font instead of stopping: fc-match first, then the first TrueType file fc-list knows.
// Only static TrueType outlines: CFF (.otf, Noto CJK) crashes the game's font engine and variable fonts are skipped.
// The fontconfig tools are run rather than linked, so a system without them simply finds nothing here.
#ifdef __linux__
#include <stdio.h>
#include <string.h>
#include <strings.h>

static int mk8_font_line(const char *command, char *out, size_t size) {
    FILE *p = popen(command, "r");
    if (!p) return 0;
    char line[1024];
    int found = 0;
    while (!found && fgets(line, sizeof line, p)) {
        line[strcspn(line, "\r\n")] = 0;
        char *tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = 0;  // ("TrueType\t<file>")
        if (strcmp(line, "TrueType")) continue;
        const char *file = tab + 1;
        size_t n = strlen(file);
        if (n < 5 || n >= size || (strcasecmp(file + n - 4, ".ttf") && strcasecmp(file + n - 4, ".ttc"))) continue;
        FILE *f = fopen(file, "rb");
        if (!f) continue;
        fclose(f);
        memcpy(out, file, n + 1);
        found = 1;
    }
    pclose(p);
    return found;
}

static int mk8_fontconfig_truetype(char *out, size_t size) {
    return mk8_font_line("fc-match -f '%{fontformat}\\t%{file}\\n' "
                         "'sans-serif:fontformat=TrueType:variable=false:lang=en' 2>/dev/null", out, size) ||
           mk8_font_line("fc-list -f '%{fontformat}\\t%{file}\\n' ':fontformat=TrueType:variable=false:lang=en' "
                         "2>/dev/null", out, size);
}
#endif
