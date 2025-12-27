#include "snippets/snippets.h"

static const char *SNIPS[SNIP_COUNT] = {
    [SNIP_HELLO]          = "Hello from LVGL!\n",

    [SNIP_ICD_AF]         = "I48.0\n",
    [SNIP_ICD_SICK_SINUS] = "I49.5\n",
    [SNIP_ICD_AVBLOCK1]   = "I44.0\n",
    [SNIP_ICD_AVBLOCK2]   = "I44.1\n",
    [SNIP_ICD_LBBB]       = "I44.7\n",
    [SNIP_ICD_VT]         = "I47.2\n",

    [SNIP_TEMPLATE_1]     = "Dx: \nRx: \nPlan: \n",
    [SNIP_TEMPLATE_2]     = "Holter: \nEcho: \nLabs: \n",

    [SNIP_ARROW]          = " -> ",
    [SNIP_OK]             = "OK\n",
    [SNIP_DATE_PLACEHOLDER] = "2025-12-23\n",
};

static const char *LABELS[SNIP_COUNT] = {
    [SNIP_HELLO]          = "HELLO",

    [SNIP_ICD_AF]         = "I48.0",
    [SNIP_ICD_SICK_SINUS] = "I49.5",
    [SNIP_ICD_AVBLOCK1]   = "I44.0",
    [SNIP_ICD_AVBLOCK2]   = "I44.1",
    [SNIP_ICD_LBBB]       = "I44.7",
    [SNIP_ICD_VT]         = "I47.2",

    [SNIP_TEMPLATE_1]     = "TPL1",
    [SNIP_TEMPLATE_2]     = "TPL2",

    [SNIP_ARROW]          = "->",
    [SNIP_OK]             = "OK",
    [SNIP_DATE_PLACEHOLDER] = "DATE",
};

const char *snippets_get(snippet_id_t id)
{
    if ((int)id < 0 || id >= SNIP_COUNT) return "";
    const char *s = SNIPS[id];
    return s ? s : "";
}

const char *snippets_label(snippet_id_t id)
{
    if ((int)id < 0 || id >= SNIP_COUNT) return "";
    const char *s = LABELS[id];
    return s ? s : "";
}