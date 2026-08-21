#include "snippets/snippets.h"

// Fallback snippets array for single-page 5x4 grid
static const char *SNIPS[SNIP_COUNT] = {
    [SNIP_0]  = "code .\n",
    [SNIP_1]  = "git status\n",
    [SNIP_2]  = "echo Lithuanian UTF-8\n",
    [SNIP_3]  = "npm run build\n",
    [SNIP_4]  = "git pull\n",
    [SNIP_5]  = "I48.0\n",
    [SNIP_6]  = "I49.5\n",
    [SNIP_7]  = "I44.0\n",
    [SNIP_8]  = "I44.1\n",
    [SNIP_9]  = "I44.7\n",
    [SNIP_10] = "I47.2\n",
    [SNIP_11] = "Dx: \nRx: \nPlan: \n",
    [SNIP_12] = "Holter: \nEcho: \nLabs: \n",
    [SNIP_13] = " -> ",
    [SNIP_14] = "OK\n",
    [SNIP_15] = "2026-08-21\n",
    [SNIP_16] = "git push\n",
    [SNIP_17] = "clear\n",
    [SNIP_18] = "ls -la\n",
    [SNIP_19] = "docker ps\n",
};

// Fallback button labels displayed on the 5x4 UI
static const char *LABELS[SNIP_COUNT] = {
    [SNIP_0]  = "Code",
    [SNIP_1]  = "Git Status",
    [SNIP_2]  = "Žiūrėti",
    [SNIP_3]  = "Build",
    [SNIP_4]  = "Git Pull",
    [SNIP_5]  = "I48.0",
    [SNIP_6]  = "I49.5",
    [SNIP_7]  = "I44.0",
    [SNIP_8]  = "I44.1",
    [SNIP_9]  = "I44.7",
    [SNIP_10] = "I47.2",
    [SNIP_11] = "TPL1",
    [SNIP_12] = "TPL2",
    [SNIP_13] = "->",
    [SNIP_14] = "OK",
    [SNIP_15] = "DATE",
    [SNIP_16] = "Push",
    [SNIP_17] = "Clear",
    [SNIP_18] = "List",
    [SNIP_19] = "Docker",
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
