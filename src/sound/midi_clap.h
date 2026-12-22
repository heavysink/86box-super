/* Discovery shared by the two CLAP MIDI outputs. */
#pragma once

#include "clap/clap_host.h"

#define EMU88_ID_PREFIX "com.theusualsuspects.88emuclapheadless."

int      midi_clap_scan(int (*match)(const clap_plugin_info_t *, void *), void *priv);
uint64_t emu88_model_mask(const char *plugin_id);
