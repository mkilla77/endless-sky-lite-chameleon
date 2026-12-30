// Toolchain probe: what does the newlib/libstdc++ of riscv-none-elf-gcc give
// a bare-metal rv32 program run under qemu-riscv32 (Linux user mode)?
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <malloc.h>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <filesystem>
#include <mutex>
#include <functional>
#if defined(_GLIBCXX_HAS_GTHREADS)
#include <thread>
#include <future>
#include <condition_variable>
#endif

extern "C" int _getentropy(void *buf, size_t len)
{
	unsigned char *b = static_cast<unsigned char *>(buf);
	for(size_t i = 0; i < len; ++i)
		b[i] = static_cast<unsigned char>(i * 151 + 7);
	return 0;
}

int main(int argc, char **argv)
{
	std::printf("argc=%d argv0=%s\n", argc, argc ? argv[0] : "-");
#if defined(_GLIBCXX_HAS_GTHREADS)
	std::printf("gthreads: yes\n");
#else
	std::printf("gthreads: no\n");
#endif
	std::printf("sizeof(void*)=%u long=%u double=%u long double=%u\n",
		unsigned(sizeof(void*)), unsigned(sizeof(long)), unsigned(sizeof(double)), unsigned(sizeof(long double)));
	std::map<std::string, std::vector<int>> m;
	for(int i = 0; i < 1000; ++i)
		m[std::to_string(i)].push_back(i);
	std::printf("map size %u\n", unsigned(m.size()));

	const char *path = argc > 1 ? argv[1] : "probe.cpp";
	std::ifstream in(path, std::ios::binary);
	std::stringstream ss;
	ss << in.rdbuf();
	std::printf("read %s: %u bytes, good=%d\n", path, unsigned(ss.str().size()), int(bool(in)));

	std::filesystem::path p(path);
	std::printf("fs path filename=%s ext=%s\n", p.filename().string().c_str(), p.extension().string().c_str());
	std::error_code ec;
	bool ex = std::filesystem::exists(p, ec);
	std::printf("fs exists=%d ec=%d (%s)\n", int(ex), ec.value(), ec.message().c_str());
	try {
		int n = 0;
		for(auto &e : std::filesystem::directory_iterator(p.parent_path().empty() ? "." : p.parent_path()))
			if(++n < 3) std::printf("  dir entry %s\n", e.path().string().c_str());
		std::printf("dir entries %d\n", n);
	} catch(const std::exception &e) {
		std::printf("directory_iterator throws: %s\n", e.what());
	}

	void *big = std::malloc(8 << 20);
	std::printf("malloc 8MB %s\n", big ? "ok" : "failed");
	std::free(big);
	struct mallinfo mi = mallinfo();
	std::printf("mallinfo arena=%d uordblks=%d\n", mi.arena, mi.uordblks);
	return 0;
}
