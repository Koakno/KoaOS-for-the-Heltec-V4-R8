// A KoaOS link node on a PC: SLIP over stdin/stdout, files under argv[1]. Used by test_link.py.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include <poll.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <dirent.h>
#include "../../KoaOS/koa_link.h"
struct IO : LkIO {
  std::string root; FILE* r = 0; FILE* w = 0;
  void send(const uint8_t* p, int n) override {
    uint8_t o[600]; int k = 0; o[k++] = 0xC0;
    for (int i = 0; i < n; i++) { if (p[i] == 0xC0) { o[k++] = 0xDB; o[k++] = 0xDC; } else if (p[i] == 0xDB) { o[k++] = 0xDB; o[k++] = 0xDD; } else o[k++] = p[i]; }
    o[k++] = 0xC0; if (write_(o, k) < 0) exit(0);
  }
  static int write_(const uint8_t* p, int n) { return (int)::write(1, p, n); }
  bool openRead(const char* path, uint32_t* size) override { r = fopen((root + path).c_str(), "rb"); if (!r) return false; fseek(r, 0, SEEK_END); *size = ftell(r); return true; }
  int readAt(uint32_t off, uint8_t* b, int n) override { if (!r) return -1; fseek(r, off, SEEK_SET); return (int)fread(b, 1, n, r); }
  void closeRead() override { if (r) fclose(r); r = 0; }
  bool openWrite() override { w = fopen((root + "/.part").c_str(), "wb"); return w; }
  bool write(const uint8_t* b, int n) override { return w && fwrite(b, 1, n, w) == (size_t)n; }
  bool commit(const char* name, char* saved, int cap) override { if (!w) return false; fclose(w); w = 0; snprintf(saved, cap, "%s", name); return rename((root + "/.part").c_str(), (root + "/inbox/" + name).c_str()) == 0; }
  void discard() override { if (w) fclose(w); w = 0; remove((root + "/.part").c_str()); }
  uint32_t freeSpace() override { return 4000000; }
  bool shareEntry(int i, char* name, int cap, uint32_t* size) override {
    DIR* d = opendir((root + "/share").c_str()); if (!d) return false;
    int k = 0; bool hit = false;
    while (dirent* e = readdir(d)) { if (e->d_name[0] == '.') continue; if (k++ == i) { struct stat st; stat((root + "/share/" + e->d_name).c_str(), &st); snprintf(name, cap, "%s", e->d_name); *size = st.st_size; hit = true; break; } }
    closedir(d); return hit;
  }
  void event(const char* t) override { fprintf(stderr, "[board] %s\n", t); }
};
static uint32_t ms() { timeval t; gettimeofday(&t, 0); return (uint32_t)(t.tv_sec * 1000ULL + t.tv_usec / 1000); }
int main(int, char** argv) {
  IO io; io.root = argv[1];
  static KoaLink l; l.begin(&io, 0x1234abcd, "board", 0, 99); l.autoAccept = true;
  uint8_t pkt[300]; int n = 0; bool esc = false;
  for (;;) {
    pollfd p = {0, POLLIN, 0};
    if (poll(&p, 1, 5) > 0) {
      uint8_t b[4096]; int got = read(0, b, sizeof b); if (got <= 0) return 0;
      for (int i = 0; i < got; i++) { uint8_t c = b[i];
        if (c == 0xC0) { if (n) l.packet(pkt, n, ms()); n = 0; esc = false; }
        else if (c == 0xDB) esc = true;
        else { if (esc) { c = c == 0xDC ? 0xC0 : 0xDB; esc = false; } if (n < 300) pkt[n++] = c; } }
    }
    l.tick(ms());
  }
}
