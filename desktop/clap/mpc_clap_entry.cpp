// mpc_clap_entry.cpp - the CLAP entry point on its own, for builds that compile mpc_clap.cpp with
// MPC_CLAP_SEPARATE_ENTRY into a static library (clap-wrapper's "clap-first" VST3 builds).
#include <clap/clap.h>

bool CLAP_ABI mpc_clap_entry_init(const char* path);
void CLAP_ABI mpc_clap_entry_deinit();
const void* CLAP_ABI mpc_clap_entry_get_factory(const char* id);

extern "C" {
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wattributes"
#endif
CLAP_EXPORT const clap_plugin_entry_t clap_entry = { CLAP_VERSION, mpc_clap_entry_init, mpc_clap_entry_deinit,
                                                     mpc_clap_entry_get_factory };
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif
}
