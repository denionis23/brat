#include <stdint.h>
typedef struct { int32_t x; int32_t y; } pt_t;
int32_t pt_sum(const pt_t *p);
double pt_scale(double v, int32_t k);
enum color { RED, GREEN = 5, BLUE };
#define PT_MAX 100
