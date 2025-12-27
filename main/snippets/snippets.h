#pragma once
#include <stdint.h>

typedef enum {
    SNIP_HELLO = 0,

    // --- ICD / common codes ---
    SNIP_ICD_AF,          // I48.0
    SNIP_ICD_SICK_SINUS,  // I49.5
    SNIP_ICD_AVBLOCK1,    // I44.0
    SNIP_ICD_AVBLOCK2,    // I44.1
    SNIP_ICD_LBBB,        // I44.7
    SNIP_ICD_VT,          // I47.2

    // --- workflow text ---
    SNIP_TEMPLATE_1,
    SNIP_TEMPLATE_2,

    // --- punctuation / helpers ---
    SNIP_ARROW,           // ->
    SNIP_OK,              // OK
    SNIP_DATE_PLACEHOLDER,

    SNIP_COUNT
} snippet_id_t;

const char *snippets_get(snippet_id_t id);
const char *snippets_label(snippet_id_t id);   // what to show on the button