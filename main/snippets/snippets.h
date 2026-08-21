#pragma once
#include <stdint.h>

typedef enum {
    SNIP_0 = 0,
    SNIP_1,
    SNIP_2,
    SNIP_3,
    SNIP_4,
    SNIP_5,
    SNIP_6,
    SNIP_7,
    SNIP_8,
    SNIP_9,
    SNIP_10,
    SNIP_11,
    SNIP_12,
    SNIP_13,
    SNIP_14,
    SNIP_15,
    SNIP_16,
    SNIP_17,
    SNIP_18,
    SNIP_19,

    SNIP_COUNT
} snippet_id_t;

const char *snippets_get(snippet_id_t id);
const char *snippets_label(snippet_id_t id);
