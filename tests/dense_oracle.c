/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#include <stdint.h>
#include <stddef.h>
/* Independent oracle helper: pair count for a single key. */
uint64_t dense_pair_count(const uint8_t *x, size_t n, unsigned lag, uint8_t a, uint8_t b) { size_t i; uint64_t c=0; for(i=lag;i<n;i++) if(x[i-lag]==a&&x[i]==b)c++; return c; }
