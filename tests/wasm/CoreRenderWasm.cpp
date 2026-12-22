// WebAssembly side of the render comparison (see tests/CoreRender.h). Build: web/test_wasm_render.mjs --build or web/build_render.sh
#include <string>
#include "../CoreRender.h"

namespace { std::vector<corerender::Scenario> list; std::vector<float> last; }

extern "C"
{
    int cr_count() { if (list.empty()) list = corerender::scenarios(); return (int) list.size(); }
    const char* cr_name(int i) { return list[(size_t) i].name.c_str(); }
    int cr_render(int i) { last = corerender::render(list[(size_t) i]); return (int) last.size(); }   // number of floats
    const float* cr_data() { return last.data(); }
}
