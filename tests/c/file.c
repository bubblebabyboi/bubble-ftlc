#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char** argv) {
    char name[500];
    snprintf(name, sizeof name, "%s.data", argv[0]); // next to the program
    FILE* f = fopen(name, "wb");
    if (!f) return perror(name), 1;
    for (int k = 0; k < 5000; ++k) fprintf(f, "line %d\n", k);
    printf("%ld ", ftell(f)), printf("%d\n", fclose(f));
    f = fopen(name, "rb");
    char line[50];
    int n = 0, sum = 0;
    while (fgets(line, sizeof line, f)) ++n, sum += atoi(line + 5);
    printf("%d %d %d\n", n, sum, feof(f) != 0);
    fseek(f, 100, SEEK_SET), printf("%d ", fgetc(f)), ungetc('U', f), printf("%c", fgetc(f)), printf("%c %ld\n", fgetc(f), ftell(f));
    fseek(f, -5, SEEK_END), printf("%zu ", fread(line, 1, 50, f)), printf("%.4s\n", line);
    rewind(f), n = 0;
    while (fscanf(f, "line %d ", &sum) == 1) ++n;
    printf("%d %d\n", n, sum), fclose(f);
    f = fopen(name, "a+"), fputs("more", f), fseek(f, 0, SEEK_END), printf("%ld\n", ftell(f)), fclose(f);
    f = fopen(name, "r+"), fputs("LINE", f), rewind(f), printf("%s", fgets(line, 50, f)), fclose(f);
    printf("%d ", remove(name)), printf("%d %d\n", fopen(name, "r") == 0, errno == ENOENT);
    printf("%d %d\n", argc, argv[argc] == 0);
    for (int c; (c = getchar()) != EOF;) putchar(c);
    char* large = malloc(200000);
    memset(large, 'x', 199999), large[199999] = 0, printf("%zu\n", strlen(large)), fwrite(large, 1, 70000, stdout), puts("");
}
