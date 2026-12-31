#include "Unpack.h"

#include <fstream>
#include <memory>
#include <vector>

#include "../../Libs/zstd/zstd.h"

bool UnpackZstd(const std::filesystem::path& from, const std::filesystem::path& to)
{
    std::ifstream input(from, std::ios::binary);
    std::ofstream output(to, std::ios::binary | std::ios::trunc);
    const std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> context(ZSTD_createDCtx(), ZSTD_freeDCtx);
    if (!input || !output || !context)
        return false;

    std::vector<char> packed(ZSTD_DStreamInSize());
    std::vector<char> plain(ZSTD_DStreamOutSize());
    size_t left = 1; // 0 only at the end of a whole frame
    while (input.read(packed.data(), static_cast<std::streamsize>(packed.size())), input.gcount() > 0)
    {
        ZSTD_inBuffer in{ packed.data(), static_cast<size_t>(input.gcount()), 0 };
        bool more = true; // a full output buffer can hide bytes still inside the decoder
        while (in.pos < in.size || more)
        {
            ZSTD_outBuffer out{ plain.data(), plain.size(), 0 };
            left = ZSTD_decompressStream(context.get(), &out, &in);
            if (ZSTD_isError(left) || !output.write(plain.data(), static_cast<std::streamsize>(out.pos)))
                return false;
            more = left != 0 && out.pos == out.size;
        }
    }
    output.close();
    return left == 0 && input.eof() && !output.fail();
}
