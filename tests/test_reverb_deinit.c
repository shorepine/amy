#include <stdio.h>
#include <stdlib.h>

#include "amy.h"
#include "delay.h"

void delay_ms(uint32_t ms) { (void)ms; }

int main(void) {
    reverb_params_t *rev = new_reverb();
    if (!rev) {
        fprintf(stderr, "FAIL: new_reverb returned NULL\n");
        return 1;
    }

    rev->delay_1 = NULL;
    rev->delay_2 = new_delay_line(64, 16, 0);
    rev->ref_1 = new_delay_line(64, 16, 0);
    if (!rev->delay_2 || !rev->ref_1) {
        fprintf(stderr, "FAIL: new_delay_line returned NULL\n");
        return 1;
    }

    deinit_stereo_reverb(rev);

    if (rev->delay_2 != NULL || rev->ref_1 != NULL) {
        fprintf(stderr, "FAIL: deinit_stereo_reverb did not release partial allocations when delay_1 is NULL\n");
        return 1;
    }

    deinit_stereo_reverb(NULL);
    delete_reverb(rev);
    printf("PASS\n");
    return 0;
}
