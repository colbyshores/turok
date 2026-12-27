/* fx_stage_stub.h -- what the renderer's stage gives the effects (port/src/tgfx_stage.h), for the tools/test_fx_*.py fixtures, over the fixture's
 * own s_nmtx_proj. */
FxGate g_fx_gate;
const float *turok_stage_projection(void) { return s_nmtx_proj; }
void turok_stage_set_projection(const float m[16]) { memcpy(s_nmtx_proj, m, sizeof s_nmtx_proj); }
