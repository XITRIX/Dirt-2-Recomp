#include "shims/d3d11/upload_worker.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

int main() {
    using shim::d3d11::UploadWorker;
    assert(UploadWorker(true).helper_count() == 1);
    constexpr size_t limit = UploadWorker::minimum;
    constexpr size_t max_size = 8 * 1024 * 1024;
    std::vector<uint8_t> src(max_size + 128), dst(src.size());
    for (size_t i = 0; i < src.size(); ++i)
        src[i] = uint8_t((i * 13 + (i >> 17)) % 251);

    size_t assisted = 0;
    for (unsigned round = 0; round < 6; ++round) {
        const bool enabled = round != 0;
        const unsigned helpers = round % 2 + 1;
        UploadWorker worker(enabled, helpers);
        assert(worker.helper_count() == (enabled ? helpers : 0));
        assert(worker.available() == enabled);
        for (size_t i = 0; i < 80; ++i) {
            const size_t sizes[] = {0, 257, limit - 1, limit, limit + 1, limit + 131071,
                                    limit * 2 + i, max_size, UploadWorker::second_minimum - 1,
                                    UploadWorker::second_minimum, UploadWorker::second_minimum + 1};
            const auto n = sizes[i % std::size(sizes)];
            auto* out = dst.data() + 16 + (i % 3 ? 0 : 1);
            auto* in = src.data() + i;
            std::memset(out - 1, 0xfd, n + 2);
            size_t second = SIZE_MAX;
            const auto helped = worker.copy(out, in, n, &second);
            assert(second <= helped);
            if (n < UploadWorker::second_minimum || helpers == 1) assert(second == 0);
            if (!enabled || n < limit) assert(helped == 0);
            assert(helped <= n);
            assisted += helped;
            assert(std::memcmp(out, in, n) == 0);
            assert(out[-1] == 0xfd && out[n] == 0xfd);
        }
    }
    // Scheduling is up to the host. A late helper may legally copy zero.
    std::printf("Upload helper copied %zu bytes\n", assisted);
}
