// PC test of romfs_path_source.cpp's kept image file, with FS's calls faked.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
#include <atomic>

#include "codefs_identity.hpp"
#include "resident_adapter.hpp"

using namespace LayeredFs;

static std::atomic<int> opens{0}, releases{0}, live{0}, fail_next{0};
static std::atomic<bool> shared_use{false};

struct FakeFile { std::atomic<int> id{0}; char tag = 0; std::atomic<int> users{0}; };

static uint32_t fakeOpen(void*, CodeFsFileOutput* out, const char* path, uint32_t) {
    FakeFile* f = new FakeFile;   // never freed: a released one stays told apart
    f->id = 1;
    f->tag = path[std::strlen(path) - 1];   // the path's last letter is the file's contents
    *out->value = f;
    opens++; live++;
    return 0;
}
static uint32_t fakeRead(void* file, uint64_t* out, int64_t offset, const FileBuffer* buffer,
                         int64_t size, uint32_t) {
    FakeFile* f = static_cast<FakeFile*>(file);
    if (f->id != 1) { std::printf("READ OF A RELEASED FILE\n"); std::abort(); }
    if (f->users++) shared_use = true;
    if (fail_next.exchange(0)) { f->users--; return 0x1234; }
    for (int64_t i = 0; i < size; i++)
        static_cast<char*>(buffer->data)[i] = char(f->tag + ((offset + i) & 7));
    *out = uint64_t(size);
    f->users--;
    return 0;
}
static void fakeRelease(void* file) {
    FakeFile* f = static_cast<FakeFile*>(file);
    if (f->id.exchange(0) != 1) { std::printf("DOUBLE RELEASE\n"); std::abort(); }
    releases++; live--;
}

extern "C" {
void* layeredfsSdFilesystem = &opens;
uintptr_t layeredfsFsFileRead = reinterpret_cast<uintptr_t>(&fakeRead);
uintptr_t layeredfsFsFileRelease = reinterpret_cast<uintptr_t>(&fakeRelease);
uintptr_t layeredfsCodeFsOpenFileOriginal = reinterpret_cast<uintptr_t>(&fakeOpen);
static ResidentRoot g_root;
const ResidentContext* layeredfsContext =
    reinterpret_cast<const ResidentContext*>(&g_root);
uint32_t layeredfsReadUsbSource(uint64_t, void*, uint64_t) { return 1; }
void* layeredfsDiagBegin(uint64_t, uint64_t, uint64_t, const char*, const char*) { return nullptr; }
static std::atomic<int> diag_failed{0}, diag_reopened{0};
void layeredfsDiagEnd(void*, uint32_t result) { if (result) diag_failed++; }
void layeredfsDiagReopened() { diag_reopened++; }
uint32_t layeredfsReadPathSource(void* source, uint64_t offset, void* destination, uint64_t size);
void layeredfsCloseImageFiles();
}

std::uint32_t LayeredFs::readFileSource(void* source, std::uint64_t offset, void* destination,
                                        std::uint64_t size) {
    const FileSource& file = *static_cast<const FileSource*>(source);
    std::uint64_t got = 0;
    const FileBuffer buffer = {destination, size};
    const uint32_t result = file.read(file.file, &got, int64_t(file.base_offset + offset), &buffer,
                                      int64_t(size), 0);
    return result ? result : got == size ? 0 : 0xd401;
}

static int failures = 0;
#define CHECK(what) do { if (!(what)) { failures++; std::printf("FAILED line %d: %s\n", __LINE__, #what); } } while (0)

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    static const char image_a[] = "sdmc:/x/romfs.binA";
    static const char image_b[] = "sdmc:/y/romfs.binB";
    static const char folder[] = "sdmc:/x/romfs";
    PathSource a = {image_a, nullptr, 0, 1 << 20};
    PathSource a2 = {image_a, nullptr, 4096, 1 << 19};   // another range of the same image
    PathSource b = {image_b, nullptr, 0, 1 << 20};
    PathSource loose = {folder, "/fileL", 0, 4096};
    char buffer[64];

    // 1. one open for many reads; the bytes are the file's
    for (int i = 0; i < 100; i++) CHECK(layeredfsReadPathSource(&a, uint64_t(i) * 8, buffer, 16) == 0);
    CHECK(buffer[0] == 'A' && opens == 1 && releases == 0 && live == 1);
    CHECK(layeredfsReadPathSource(&a2, 0, buffer, 8) == 0 && opens == 1);
    // 2. a loose file is opened and released each time
    CHECK(layeredfsReadPathSource(&loose, 0, buffer, 8) == 0 && buffer[0] == 'L');
    CHECK(opens == 2 && releases == 1 && live == 1);
    // 3. another image while the first is kept: read rightly, never kept
    CHECK(layeredfsReadPathSource(&b, 0, buffer, 8) == 0 && buffer[0] == 'B');
    CHECK(opens == 3 && releases == 2 && live == 1);
    CHECK(layeredfsReadPathSource(&a, 0, buffer, 8) == 0 && buffer[0] == 'A' && opens == 3);
    // 4. a kept file that fails: released, opened again, the read succeeds
    fail_next = 1;
    CHECK(layeredfsReadPathSource(&a, 0, buffer, 8) == 0 && buffer[0] == 'A');
    CHECK(opens == 4 && releases == 3 && live == 1);
    CHECK(diag_reopened == 1 && diag_failed == 0);
    // 5. a fresh file that fails: the error comes back, nothing is kept
    layeredfsCloseImageFiles();
    CHECK(live == 0);
    fail_next = 1;
    CHECK(layeredfsReadPathSource(&a, 0, buffer, 8) == 0x1234 && live == 0);
    CHECK(diag_reopened == 1 && diag_failed == 1);
    // 6. the retire hook closes it; the other image can then be the kept one
    CHECK(layeredfsReadPathSource(&a, 0, buffer, 8) == 0 && live == 1);
    layeredfsCloseImageFiles();
    CHECK(live == 0 && (g_root.image_path & ((1ull << 48) - 1)) == 0);
    const int before = opens;
    for (int i = 0; i < 10; i++) CHECK(layeredfsReadPathSource(&b, 0, buffer, 8) == 0 && buffer[0] == 'B');
    CHECK(opens == before + 1 && live == 1);
    layeredfsCloseImageFiles();
    // 7. bounds
    CHECK(layeredfsReadPathSource(&a, (1 << 20) - 4, buffer, 8) == 0xd401 && live == 0);

    // 8. six workers and a retire hook at once: no file used by two, none read after release
    std::atomic<bool> stop{false};
    std::atomic<long> reads{0}, wrong{0};
    std::vector<std::thread> workers;
    for (int t = 0; t < 6; t++)
        workers.emplace_back([&, t] {
            char mine[32];
            PathSource* which = t == 5 ? &b : (t & 1) ? &a2 : &a;
            const char want = t == 5 ? 'B' : 'A';
            while (!stop) {
                if (layeredfsReadPathSource(which, 8, mine, 16) != 0 || mine[0] != want) wrong++;
                reads++;
            }
        });
    std::thread closer([&] { while (!stop) { layeredfsCloseImageFiles(); std::this_thread::yield(); } });
    std::this_thread::sleep_for(std::chrono::seconds(4));
    stop = true;
    for (auto& w : workers) w.join();
    closer.join();
    layeredfsCloseImageFiles();
    std::printf("threads: %ld reads, %d opens, %d releases, %d left open, %ld wrong\n",
                reads.load(), opens.load(), releases.load(), live.load(), wrong.load());
    CHECK(wrong == 0 && live == 0 && !shared_use && opens == releases);

    // 9. without the closer: at most two files stay open
    stop = false;
    wrong = 0;
    const int opens_before = opens;
    workers.clear();
    for (int t = 0; t < 4; t++)
        workers.emplace_back([&] { char mine[32]; while (!stop) { if (layeredfsReadPathSource(&a, 8, mine, 16)) wrong++; reads++; } });
    std::this_thread::sleep_for(std::chrono::seconds(2));
    stop = true;
    for (auto& w : workers) w.join();
    std::printf("steady: %d opens more, %d left open\n", opens.load() - opens_before, live.load());
    CHECK(live <= 2 && live >= 1 && wrong == 0 && !shared_use);
    layeredfsCloseImageFiles();
    CHECK(live == 0);
    std::printf(failures ? "FAILED (%d)\n" : "keep-open test: PASS\n", failures);
    return failures ? 1 : 0;
}
