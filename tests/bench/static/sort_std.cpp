// ідіоматичний C++: std::vector + std::sort на тих самих 5M числах
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

int main() {
    auto t0 = std::chrono::steady_clock::now();
    const int64_t n = 5000000;
    std::vector<int64_t> a(n);
    uint64_t x = 88172645463325252ULL;
    for (auto &v : a) { x = x * 6364136223846793005ULL + 1442695040888963407ULL; v = (int64_t)(x >> 20); }
    std::sort(a.begin(), a.end());
    int64_t c = 0;
    for (int64_t i = 0; i < n; i += 9973) c ^= a[i] + i;
    if (!std::is_sorted(a.begin(), a.end())) c = -1;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::printf("std::sort(5M) = %lld\nstd::sort мс %lld\n", (long long)c, (long long)ms);
}
