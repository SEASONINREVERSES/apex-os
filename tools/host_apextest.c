#include <stdio.h>
#include "apex_test.h"

int main(void) {
    ULONG failures = ApexRunSharedUnitTests();
    return (failures == 0U) ? 0 : 1;
}
