// A trap that nobody handles says what it was and ends the program.
#include <stdio.h>

int main(int argc, char** argv) {
    printf("%d %s %d\n", argc, argv[0], argv[1] == 0);
    *(volatile int*)8 = 1;
    printf("not reached\n");
}
