// Stands for the app.
#include <stdio.h>
#include "ios.h"

int main(void) {
    int out = biroh_on_ios();
    if (blood_last_trap_code()) { fprintf(stderr, "trap: %s\n", blood_last_trap_msg()); return 3; }
    return out;
}
