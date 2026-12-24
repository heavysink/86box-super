/* Discovery and render scheduling shared by the two CLAP MIDI outputs. */
#pragma once

#include <stdatomic.h>
#include <86box/runctl.h>
#include <86box/thread.h>
#include "clap/clap_host.h"

#define EMU88_ID_PREFIX "com.theusualsuspects.88emuclapheadless."

int      midi_clap_scan(int (*match)(const clap_plugin_info_t *, void *), void *priv);
uint64_t emu88_model_mask(const char *plugin_id);

static inline void
midi_clap_request_render(atomic_uint *pending, event_t *event)
{
    /* Only the poll thread adds work. Keep at most one fast-forward block
       pending, even if fast-forward ends before the renderer wakes up. */
    if (runctl_fast_forwarding() && atomic_load(pending))
        return;
    if (atomic_fetch_add(pending, 1) == 0)
        thread_set_event(event);
}
