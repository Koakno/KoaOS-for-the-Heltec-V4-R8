// koa_link.h -- KoaOS link protocol: beacons, messages and file transfer in packets of 250 bytes or less.
// Portable C++ with no radio code (host-testable). tools/koalink.py speaks the same protocol: change both together.
//
// packet: 'K' ver type flags src[4] dst[4] seq[2] len payload... crc16[2]      (integers little-endian)
#ifndef KOA_LINK_H
#define KOA_LINK_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LK_MAX 250
#define LK_HDR 15
#define LK_PAY (LK_MAX - LK_HDR - 2)
#define LK_CHUNK 200
#define LK_WINDOW 4
#define LK_ALL 0xFFFFFFFFu
#define LK_DEVS 12
#define LK_LOG 24
#define LK_TEXT 160
#define LK_NAME 16
#define LK_FNAME 40

enum { LT_HELLO = 1, LT_MSG, LT_ACK, LT_OFFER, LT_ACCEPT, LT_REJECT, LT_DATA, LT_DACK, LT_DONE, LT_ABORT, LT_LS, LT_LSR, LT_GET, LT_ERR };

// ---------------- SHA-256 ----------------
struct LkSha {
  uint32_t h[8]; uint8_t b[64]; uint64_t n;
  static uint32_t ror(uint32_t x, int r) { return (x >> r) | (x << (32 - r)); }
  void init() {
    static const uint32_t i[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    memcpy(h, i, sizeof(h)); n = 0;
  }
  void block() {
    static const uint32_t K[64] = {
      0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
      0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
      0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
      0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++) w[i] = ((uint32_t)b[i*4] << 24) | ((uint32_t)b[i*4+1] << 16) | (b[i*4+2] << 8) | b[i*4+3];
    for (int i = 16; i < 64; i++) w[i] = w[i-16] + (ror(w[i-15],7) ^ ror(w[i-15],18) ^ (w[i-15] >> 3)) + w[i-7] + (ror(w[i-2],17) ^ ror(w[i-2],19) ^ (w[i-2] >> 10));
    memcpy(v, h, sizeof(v));
    for (int i = 0; i < 64; i++) {
      uint32_t t1 = v[7] + (ror(v[4],6) ^ ror(v[4],11) ^ ror(v[4],25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
      uint32_t t2 = (ror(v[0],2) ^ ror(v[0],13) ^ ror(v[0],22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
      for (int j = 7; j > 0; j--) v[j] = v[j-1];
      v[4] += t1; v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) h[i] += v[i];
  }
  void add(const uint8_t* p, int len) { for (int i = 0; i < len; i++) { b[n++ % 64] = p[i]; if (n % 64 == 0) block(); } }
  void done(uint8_t out[32]) {
    uint64_t bits = n * 8; uint8_t c = 0x80; add(&c, 1); c = 0; while (n % 64 != 56) add(&c, 1);
    for (int i = 7; i >= 0; i--) { c = (uint8_t)(bits >> (i * 8)); add(&c, 1); }
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
  }
};

static inline uint16_t lkCrc(const uint8_t* p, int n) {      // CRC-16/CCITT-FALSE
  uint16_t c = 0xFFFF;
  while (n--) { c ^= (uint16_t)(*p++) << 8; for (int i = 0; i < 8; i++) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1); }
  return c;
}
static inline void lkPut16(uint8_t* p, uint16_t v) { p[0] = v; p[1] = v >> 8; }
static inline void lkPut32(uint8_t* p, uint32_t v) { lkPut16(p, v); lkPut16(p + 2, v >> 16); }
static inline uint16_t lkGet16(const uint8_t* p) { return p[0] | (p[1] << 8); }
static inline uint32_t lkGet32(const uint8_t* p) { return lkGet16(p) | ((uint32_t)lkGet16(p + 2) << 16); }
static inline void lkText(char* d, int cap, const uint8_t* s, int n) {      // printable copy of untrusted text
  int k = 0;
  for (int i = 0; i < n && k < cap - 1 && s[i]; i++) d[k++] = (s[i] >= 32 && s[i] < 127) ? (char)s[i] : '?';
  d[k] = 0;
}
// a file name from another device: no directories, no hidden files
static inline bool lkSafeName(const char* s) {
  int n = (int)strlen(s);
  if (n < 1 || n >= LK_FNAME || s[0] == '.') return false;
  for (int i = 0; i < n; i++) if (s[i] < 32 || s[i] > 126 || s[i] == '/' || s[i] == '\\') return false;
  return true;
}

// ---------------- what the protocol needs from its host ----------------
struct LkIO {
  virtual void send(const uint8_t* p, int n) = 0;
  virtual bool openRead(const char* path, uint32_t* size) = 0;
  virtual int  readAt(uint32_t off, uint8_t* b, int n) = 0;
  virtual void closeRead() = 0;
  virtual bool openWrite() = 0;                                   // into a temporary file
  virtual bool write(const uint8_t* b, int n) = 0;
  virtual bool commit(const char* name, char* saved, int cap) = 0; // temporary -> inbox
  virtual void discard() = 0;
  virtual uint32_t freeSpace() = 0;
  virtual bool shareEntry(int i, char* name, int cap, uint32_t* size) = 0;
  virtual void event(const char* text) = 0;                       // something worth telling the user
};

struct LkDev { uint32_t id; uint8_t kind; char name[LK_NAME]; uint32_t seen; };
struct LkMsg { uint32_t peer; char name[LK_NAME]; char text[LK_TEXT]; bool mine; uint8_t state; };  // state: 0 sending 1 delivered/received 2 failed
struct LkOut { bool used; uint32_t dst; uint16_t seq; uint8_t tries; uint32_t next; int log; int len; uint8_t pkt[LK_MAX]; };

struct KoaLink {
  LkIO* io = NULL;
  uint32_t id = 0, now = 0;
  uint8_t kind = 0;                          // 0 board, 1 computer
  char name[LK_NAME] = "koa";
  bool autoAccept = false;
  volatile uint32_t changes = 0;             // bumps whenever something a screen shows changes
  uint16_t seq = 1;

  LkDev dev[LK_DEVS] = {}; int ndev = 0;
  LkMsg log[LK_LOG] = {}; int nlog = 0;
  LkOut out[4] = {};
  uint32_t seenSrc[32] = {}; uint16_t seenSeq[32] = {}; int seenAt = 0;
  uint32_t helloAt = 0;

  // sending a file
  struct { uint8_t state; uint32_t dst, size, n, base, sentTo; uint16_t xid; uint8_t sha[32]; char name[LK_FNAME]; uint32_t next, progress; } tx = {};  // 0 idle 1 offered 2 sending
  // receiving one
  struct { uint8_t state; uint32_t src, size, n, next; uint16_t xid; uint8_t sha[32]; char name[LK_FNAME]; uint32_t heard; LkSha h; } rx = {};            // 0 idle 1 waiting for yes/no 2 receiving
  struct { uint32_t src; uint16_t xid; uint8_t ok; bool set; } finished = {};
  struct { uint32_t from, until, next; char name[LK_FNAME]; bool seen; } want = {};   // a file we asked for
  // remote listing
  struct Ls { uint32_t dev, next; int want, total, n, tries; struct { char name[LK_FNAME]; uint32_t size; } e[16]; } ls = {};

  void begin(LkIO* i, uint32_t myId, const char* nm, uint8_t k, uint32_t seed) {
    io = i; id = myId; kind = k; seq = (uint16_t)seed; tx.xid = (uint16_t)(seed >> 16);
    setName(nm); helloAt = 0;
  }
  void setName(const char* nm) { lkText(name, sizeof(name), (const uint8_t*)nm, (int)strlen(nm)); helloAt = 0; }
  void touch() { changes = changes + 1; }

  int build(uint8_t* p, uint8_t type, uint32_t dst, uint16_t s, const uint8_t* pay, int n) {
    p[0] = 'K'; p[1] = 1; p[2] = type; p[3] = 0;
    lkPut32(p + 4, id); lkPut32(p + 8, dst); lkPut16(p + 12, s); p[14] = (uint8_t)n;
    if (n) memcpy(p + LK_HDR, pay, n);
    lkPut16(p + LK_HDR + n, lkCrc(p, LK_HDR + n));
    return LK_HDR + n + 2;
  }
  void put(uint8_t type, uint32_t dst, const uint8_t* pay, int n) {
    uint8_t p[LK_MAX];
    int len = build(p, type, dst, seq++, pay, n);
    io->send(p, len);
  }
  void putX(uint8_t type, uint32_t dst, uint16_t xid, int extra = -1) {     // packets that carry a transfer id
    uint8_t b[4]; lkPut16(b, xid); int n = 2;
    if (extra >= 0) { lkPut16(b + 2, (uint16_t)extra); n = 4; }
    put(type, dst, b, n);
  }
  void say(const char* fmt, const char* a = "", const char* b = "") {
    char t[120]; snprintf(t, sizeof(t), fmt, a, b); io->event(t); touch();
  }

  // ---- devices ----
  LkDev* find(uint32_t i) { for (int k = 0; k < ndev; k++) if (dev[k].id == i) return &dev[k]; return NULL; }
  const char* who(uint32_t i) {
    static char hex[12];
    if (i == LK_ALL) return "everyone";
    LkDev* d = find(i);
    if (d) return d->name;
    snprintf(hex, sizeof(hex), "%08lx", (unsigned long)i);
    return hex;
  }
  uint32_t lookup(const char* s) {            // by name, "all", or 8 hex digits
    if (!strcmp(s, "all")) return LK_ALL;
    for (int k = 0; k < ndev; k++) if (!strcmp(dev[k].name, s)) return dev[k].id;
    char* end; unsigned long v = 0; int n = (int)strlen(s);
    if (n == 8) { v = 0; for (end = (char*)s; *end; end++) { int c = *end, d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; if (d < 0) return 0; v = v * 16 + d; } return (uint32_t)v; }
    return 0;
  }

  // ---- messages ----
  int addLog(uint32_t peer, const char* nm, const char* text, bool mine, uint8_t state) {
    if (nlog == LK_LOG) {
      memmove(log, log + 1, sizeof(LkMsg) * (LK_LOG - 1)); nlog--;
      for (int i = 0; i < 4; i++) if (out[i].used) out[i].log--;
    }
    LkMsg& m = log[nlog];
    m.peer = peer; m.mine = mine; m.state = state;
    snprintf(m.name, sizeof(m.name), "%s", nm); snprintf(m.text, sizeof(m.text), "%s", text);
    touch();
    return nlog++;
  }
  bool sendMsg(uint32_t dst, const char* text) {
    if (!dst || !*text) return false;
    uint8_t pay[LK_PAY];
    int nl = (int)strlen(name), tl = (int)strlen(text);
    if (tl > LK_TEXT - 1) tl = LK_TEXT - 1;
    pay[0] = (uint8_t)nl; memcpy(pay + 1, name, nl); memcpy(pay + 1 + nl, text, tl);
    LkOut* o = NULL;
    for (int i = 0; i < 4; i++) if (!out[i].used) { o = &out[i]; break; }
    if (!o) return false;                                          // four still waiting for an answer
    char t[LK_TEXT]; lkText(t, sizeof(t), (const uint8_t*)text, tl);
    o->log = addLog(dst, who(dst), t, true, 0);
    o->used = true; o->dst = dst; o->seq = seq; o->tries = 0; o->next = now;
    o->len = build(o->pkt, LT_MSG, dst, seq++, pay, 1 + nl + tl);
    return true;
  }

  // ---- files ----
  bool sendFile(uint32_t dst, const char* path) {
    if (tx.state || !dst || dst == LK_ALL) return false;
    uint32_t size = 0;
    const char* base = strrchr(path, '/'); base = base ? base + 1 : path;
    if (!lkSafeName(base) || !io->openRead(path, &size)) return false;
    if (size > 0xFFFFu * LK_CHUNK) { io->closeRead(); return false; }
    LkSha h; h.init();
    uint8_t b[LK_CHUNK];
    for (uint32_t off = 0; off < size;) {
      int got = io->readAt(off, b, (int)(size - off < LK_CHUNK ? size - off : LK_CHUNK));
      if (got <= 0) { io->closeRead(); return false; }
      h.add(b, got); off += got;
    }
    h.done(tx.sha);
    tx.state = 1; tx.dst = dst; tx.size = size; tx.n = (size + LK_CHUNK - 1) / LK_CHUNK; tx.base = tx.sentTo = 0;
    tx.xid++; tx.next = now; tx.progress = now;
    snprintf(tx.name, sizeof(tx.name), "%s", base);
    say("offering %s to %s", tx.name, who(dst));
    return true;
  }
  void offer() {
    uint8_t p[2 + 4 + 32 + LK_FNAME];
    int nl = (int)strlen(tx.name);
    lkPut16(p, tx.xid); lkPut32(p + 2, tx.size); memcpy(p + 6, tx.sha, 32); memcpy(p + 38, tx.name, nl);
    put(LT_OFFER, tx.dst, p, 38 + nl);
  }
  void chunk(uint32_t i) {
    uint8_t p[4 + LK_CHUNK];
    uint32_t off = i * LK_CHUNK;
    int want = (int)(tx.size - off < LK_CHUNK ? tx.size - off : LK_CHUNK);
    if (io->readAt(off, p + 4, want) != want) return;
    lkPut16(p, tx.xid); lkPut16(p + 2, (uint16_t)i);
    put(LT_DATA, tx.dst, p, 4 + want);
  }
  void endTx(const char* how) {
    if (!tx.state) return;
    io->closeRead(); tx.state = 0;
    say(how, tx.name, who(tx.dst));
  }
  void accept() {
    if (rx.state != 1) return;
    if (!io->openWrite()) { putX(LT_REJECT, rx.src, rx.xid); rx.state = 0; say("cannot write %s", rx.name); return; }
    rx.state = 2; rx.next = 0; rx.heard = now; rx.h.init();
    putX(LT_ACCEPT, rx.src, rx.xid);
    say("receiving %s from %s", rx.name, who(rx.src));
    if (!rx.n) finishRx();
  }
  void reject() {
    if (rx.state != 1) return;
    putX(LT_REJECT, rx.src, rx.xid);
    finished.src = rx.src; finished.xid = rx.xid; finished.ok = 2; finished.set = true;
    rx.state = 0; touch();
  }
  void finishRx() {
    uint8_t sha[32]; rx.h.done(sha);
    char saved[LK_FNAME + 16] = "";
    bool ok = !memcmp(sha, rx.sha, 32) && io->commit(rx.name, saved, sizeof(saved));
    if (!ok) io->discard();
    finished.src = rx.src; finished.xid = rx.xid; finished.ok = ok; finished.set = true;
    uint8_t p[3]; lkPut16(p, rx.xid); p[2] = ok;
    put(LT_DONE, rx.src, p, 3);
    rx.state = 0;
    if (ok) say("received %s from %s", saved, who(rx.src)); else say("%s arrived damaged, thrown away", rx.name);
  }
  void cancel() {                              // stop whatever is in flight
    if (tx.state) { putX(LT_ABORT, tx.dst, tx.xid); endTx("cancelled %s"); }
    if (rx.state == 2) { putX(LT_ABORT, rx.src, rx.xid); io->discard(); rx.state = 0; say("cancelled %s", rx.name); }
    else if (rx.state == 1) reject();
  }
  void list(uint32_t d) { ls.dev = d; ls.want = 0; ls.total = -1; ls.n = 0; ls.tries = 0; ls.next = now; touch(); }
  void get(uint32_t d, const char* f) {
    want.from = d; want.until = now + 10000; want.next = now; want.seen = false;
    snprintf(want.name, sizeof(want.name), "%s", f);
  }

  // ---- incoming ----
  bool duplicate(uint32_t src, uint16_t s) {
    for (int i = 0; i < 32; i++) if (seenSrc[i] == src && seenSeq[i] == s) return true;
    seenSrc[seenAt] = src; seenSeq[seenAt] = s; seenAt = (seenAt + 1) % 32;
    return false;
  }
  void packet(const uint8_t* p, int len, uint32_t t) {
    now = t;
    if (len < LK_HDR + 2 || len > LK_MAX || p[0] != 'K' || p[1] != 1) return;
    int n = p[14];
    if (len != LK_HDR + n + 2 || lkGet16(p + LK_HDR + n) != lkCrc(p, LK_HDR + n)) return;
    uint32_t src = lkGet32(p + 4), dst = lkGet32(p + 8);
    uint16_t s = lkGet16(p + 12);
    if (src == id || src == 0 || src == LK_ALL || (dst != id && dst != LK_ALL)) return;
    const uint8_t* d = p + LK_HDR;
    uint8_t type = p[2];
    LkDev* who_ = find(src);
    if (who_) who_->seen = now;
    if (type == LT_HELLO && n >= 1) {
      if (!who_) {
        if (ndev == LK_DEVS) return;
        who_ = &dev[ndev++]; who_->id = src; who_->name[0] = 0; who_->seen = now;
        helloAt = now + 100;                                        // introduce ourselves soon
      }
      char nm[LK_NAME]; lkText(nm, sizeof(nm), d + 1, n - 1);
      if (strcmp(nm, who_->name) || who_->kind != d[0]) { strcpy(who_->name, nm); who_->kind = d[0]; touch(); }
      return;
    }
    uint16_t x = n >= 2 ? lkGet16(d) : 0;
    switch (type) {
      case LT_MSG: {
        if (n < 1 || 1 + d[0] > n) return;
        if (dst == id) { uint8_t a[2]; lkPut16(a, s); put(LT_ACK, src, a, 2); }
        if (duplicate(src, s)) return;
        char nm[LK_NAME], tx_[LK_TEXT];
        lkText(nm, sizeof(nm), d + 1, d[0]); lkText(tx_, sizeof(tx_), d + 1 + d[0], n - 1 - d[0]);
        addLog(src, nm, tx_, false, 1);
        say("message from %s: %.80s", nm, tx_);
        break;
      }
      case LT_ACK:
        if (n >= 2) for (int i = 0; i < 4; i++)
          if (out[i].used && out[i].seq == x && out[i].dst == src) { out[i].used = false; if (out[i].log >= 0) log[out[i].log].state = 1; touch(); }
        break;
      case LT_OFFER: {
        if (n < 39 || dst != id) return;
        uint32_t size = lkGet32(d + 2);
        char nm[LK_FNAME];
        if (n - 38 >= LK_FNAME) { putX(LT_REJECT, src, x); return; }
        memcpy(nm, d + 38, n - 38); nm[n - 38] = 0;
        if (finished.set && finished.src == src && finished.xid == x) {          // our answer got lost
          if (finished.ok == 2) putX(LT_REJECT, src, x);
          else { uint8_t r[3]; lkPut16(r, x); r[2] = finished.ok; put(LT_DONE, src, r, 3); }
          return;
        }
        if (rx.state && rx.src == src && rx.xid == x) { rx.heard = now; if (rx.state == 2) putX(LT_ACCEPT, src, x); return; }
        if (rx.state || !lkSafeName(nm) || size > 0xFFFFu * LK_CHUNK || size + 16384 > io->freeSpace()) { putX(LT_REJECT, src, x); return; }
        rx.state = 1; rx.src = src; rx.xid = x; rx.size = size; rx.n = (size + LK_CHUNK - 1) / LK_CHUNK; rx.heard = now;
        memcpy(rx.sha, d + 6, 32); strcpy(rx.name, nm);
        bool asked = want.from == src && (int32_t)(want.until - now) > 0 && !strcmp(want.name, nm);
        if (asked) want.seen = true, want.from = 0;
        if (asked || autoAccept) accept();
        else say("%s wants to send %s (link accept / reject)", who(src), nm);
        break;
      }
      case LT_ACCEPT:
        if (tx.state == 1 && src == tx.dst && x == tx.xid) { tx.state = 2; tx.next = now; tx.progress = now; touch(); }
        break;
      case LT_REJECT:
        if (tx.state && src == tx.dst && x == tx.xid) endTx("%s was refused by %s");
        break;
      case LT_DATA: {
        if (n < 4) return;
        uint16_t i = lkGet16(d + 2);
        if (finished.set && finished.src == src && finished.xid == x) { uint8_t r[3]; lkPut16(r, x); r[2] = finished.ok == 1; put(LT_DONE, src, r, 3); return; }
        if (rx.state != 2 || rx.src != src || rx.xid != x) return;
        rx.heard = now;
        if (i == rx.next && i < rx.n) {
          int want_ = (int)(rx.size - (uint32_t)i * LK_CHUNK < LK_CHUNK ? rx.size - (uint32_t)i * LK_CHUNK : LK_CHUNK);
          if (n - 4 != want_) return;
          if (!io->write(d + 4, want_)) { putX(LT_ABORT, src, x); io->discard(); rx.state = 0; say("write failed for %s", rx.name); return; }
          rx.h.add(d + 4, want_); rx.next++;
          if (rx.next % 16 == 0) touch();
        }
        if (rx.next >= rx.n) finishRx();
        else putX(LT_DACK, src, x, (int)rx.next);
        break;
      }
      case LT_DACK:
        if (tx.state == 2 && src == tx.dst && x == tx.xid && n >= 4) {
          uint32_t got = lkGet16(d + 2);
          if (got > tx.base && got <= tx.n) { tx.base = got; tx.progress = now; tx.next = now + 300; if (got % 16 == 0) touch(); }
        }
        break;
      case LT_DONE:
        if (tx.state && src == tx.dst && x == tx.xid && n >= 3) endTx(d[2] ? "sent %s to %s" : "%s failed the check at %s");
        break;
      case LT_ABORT:
        if (tx.state && src == tx.dst && x == tx.xid) endTx("%s was cancelled by %s");
        if (rx.state && src == rx.src && x == rx.xid) { if (rx.state == 2) io->discard(); rx.state = 0; say("%s cancelled by sender", rx.name); }
        break;
      case LT_LS: {
        if (n < 2 || dst != id) return;
        uint8_t r[8 + LK_FNAME];
        char nm[LK_FNAME] = ""; uint32_t size = 0, sz; int total = 0;
        char t2[LK_FNAME];
        while (total < 64 && io->shareEntry(total, t2, sizeof(t2), &sz)) { if (total == x) { strcpy(nm, t2); size = sz; } total++; }
        lkPut16(r, x); lkPut16(r + 2, (uint16_t)total); lkPut32(r + 4, size); memcpy(r + 8, nm, strlen(nm));
        put(LT_LSR, src, r, 8 + (int)strlen(nm));
        break;
      }
      case LT_LSR: {
        if (n < 8 || src != ls.dev || x != ls.want) return;
        ls.total = lkGet16(d + 2); ls.tries = 0; ls.next = now;
        if (x < ls.total && ls.n < 16) { lkText(ls.e[ls.n].name, LK_FNAME, d + 8, n - 8); ls.e[ls.n].size = lkGet32(d + 4); ls.n++; }
        ls.want++;
        if (ls.want >= ls.total || ls.n >= 16) ls.dev = 0;      // finished; the results stay
        touch();
        break;
      }
      case LT_GET: {
        if (dst != id || n < 1 || n >= LK_FNAME) return;
        char nm[LK_FNAME]; memcpy(nm, d, n); nm[n] = 0;
        if (tx.state && tx.dst == src && !strcmp(tx.name, nm)) return;      // already offering it
        char path[LK_FNAME + 8]; snprintf(path, sizeof(path), "/share/%s", nm);
        if (!lkSafeName(nm) || !sendFile(src, path)) { const char* e = tx.state ? "busy" : "no such shared file"; put(LT_ERR, src, (const uint8_t*)e, (int)strlen(e)); }
        break;
      }
      case LT_ERR: {
        char t2[60]; lkText(t2, sizeof(t2), d, n);
        if (want.from == src) want.from = 0;
        say("%s: %s", who(src), t2);
        break;
      }
    }
  }

  // ---- timers ----
  void tick(uint32_t t) {
    now = t;
    if ((int32_t)(now - helloAt) >= 0) {
      uint8_t p[1 + LK_NAME]; p[0] = kind; int nl = (int)strlen(name); memcpy(p + 1, name, nl);
      put(LT_HELLO, LK_ALL, p, 1 + nl);
      helloAt = now + 4000;
    }
    for (int i = 0; i < ndev;) {
      if (now - dev[i].seen > 20000) { dev[i] = dev[--ndev]; touch(); } else i++;
    }
    for (int i = 0; i < 4; i++) {
      LkOut& o = out[i];
      if (!o.used || (int32_t)(now - o.next) < 0) continue;
      int limit = o.dst == LK_ALL ? 3 : 8;
      if (o.tries >= limit) {
        o.used = false;
        if (o.log >= 0) log[o.log].state = o.dst == LK_ALL ? 1 : 2;
        touch(); continue;
      }
      io->send(o.pkt, o.len); o.tries++;
      o.next = now + (o.dst == LK_ALL ? 120 : 400);
    }
    if (tx.state == 1) {
      if (now - tx.progress > 60000) endTx("no answer for %s from %s");
      else if ((int32_t)(now - tx.next) >= 0) { offer(); tx.next = now + 700; }
    } else if (tx.state == 2) {
      if (now - tx.progress > 30000) { putX(LT_ABORT, tx.dst, tx.xid); endTx("lost contact sending %s to %s"); }
      else {
        if ((int32_t)(now - tx.next) >= 0) { tx.sentTo = tx.base; tx.next = now + 300;   // nothing new: go back
          if (tx.base >= tx.n) { if (tx.n) chunk(tx.n - 1); else offer(); } }
        while (tx.sentTo < tx.n && tx.sentTo < tx.base + LK_WINDOW) { if (tx.sentTo < tx.base) tx.sentTo = tx.base; else chunk(tx.sentTo++); }
      }
    }
    if (rx.state == 1 && now - rx.heard > 60000) { rx.state = 0; touch(); }
    if (rx.state == 2 && now - rx.heard > 30000) { io->discard(); rx.state = 0; say("lost contact receiving %s", rx.name); }
    if (ls.dev && (int32_t)(now - ls.next) >= 0) {
      if (ls.tries++ > 8) { ls.dev = 0; say("no answer to the file list request"); }
      else { uint8_t p[2]; lkPut16(p, (uint16_t)ls.want); put(LT_LS, ls.dev, p, 2); ls.next = now + 400; }
    }
    if (want.from && !want.seen) {
      if ((int32_t)(now - want.until) >= 0) { want.from = 0; say("no answer for %s", want.name); }
      else if ((int32_t)(now - want.next) >= 0) { put(LT_GET, want.from, (const uint8_t*)want.name, (int)strlen(want.name)); want.next = now + 700; }
    }
  }
};
#endif
