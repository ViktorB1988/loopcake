// Native side of the wasm render comparison: CoreRender <outdir> writes names.txt and one scn_<i>.f32 per scenario (interleaved stereo floats).
#include <fstream>
#include <string>
#include "CoreRender.h"

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : ".";
    const auto list = corerender::scenarios();
    std::ofstream names(dir + "/names.txt");
    for (size_t i = 0; i < list.size(); ++i)
    {
        names << list[i].name << "\n";
        const auto data = corerender::render(list[i]);
        std::ofstream(dir + "/scn_" + std::to_string(i) + ".f32", std::ios::binary).write((const char*) data.data(), (std::streamsize) (data.size() * sizeof(float)));
    }
    std::printf("%zu scenarios\n", list.size());
    return 0;
}
