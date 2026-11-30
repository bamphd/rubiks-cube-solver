// Native two-phase Rubik's solver (C++17 port of the JS entry solver).
// Reads facelet strings (54 chars, Kociemba order U,R,F,D,L,B) one per line on stdin,
// writes one solution line per input on stdout (space-separated moves; empty line if none).
// Node-budgeted only (never the clock) so output is byte-identical across runs.
// Usage: solver <nodeBudget> <mode> <prefixCap>
//   mode 0 = faithful JS algorithm (d1 increasing, capped phase2, fwd+inverse split)
//   mode 1 = same but phase2 cap raised to <prefixCap> (use huge value for exact phase2)
//   mode 2 = incumbent first (mode 0 with 10% budget), then improvement passes at
//            total-length bound bestLen-1 with exact phase2, fwd+inverse alternating
// Nodes spent are reported on stderr as "nodes=<n>".

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <iostream>

using std::int32_t;
using std::int64_t;
using std::uint8_t;

// ------------------------------------------------------------------ cubie model
enum { URF=0, UFL=1, ULB=2, UBR=3, DFR=4, DLF=5, DBL=6, DRB=7 };
enum { UR=0, UF=1, UL=2, UB=3, DR=4, DF=5, DL=6, DB=7, FR=8, FL=9, BL=10, BR=11 };

struct CubieMove { int cp[8]; int co[8]; int ep[12]; int eo[12]; };

// The six clockwise quarter turns (U, R, F, D, L, B).
static const CubieMove BASIC[6] = {
  {{UBR,URF,UFL,ULB,DFR,DLF,DBL,DRB},{0,0,0,0,0,0,0,0},{UB,UR,UF,UL,DR,DF,DL,DB,FR,FL,BL,BR},{0,0,0,0,0,0,0,0,0,0,0,0}},
  {{DFR,UFL,ULB,URF,DRB,DLF,DBL,UBR},{2,0,0,1,1,0,0,2},{FR,UF,UL,UB,BR,DF,DL,DB,DR,FL,BL,UR},{0,0,0,0,0,0,0,0,0,0,0,0}},
  {{UFL,DLF,ULB,UBR,URF,DFR,DBL,DRB},{1,2,0,0,2,1,0,0},{UR,FL,UL,UB,DR,FR,DL,DB,UF,DF,BL,BR},{0,1,0,0,0,1,0,0,1,1,0,0}},
  {{URF,UFL,ULB,UBR,DLF,DBL,DRB,DFR},{0,0,0,0,0,0,0,0},{UR,UF,UL,UB,DF,DL,DB,DR,FR,FL,BL,BR},{0,0,0,0,0,0,0,0,0,0,0,0}},
  {{URF,ULB,DBL,UBR,DFR,UFL,DLF,DRB},{0,1,2,0,0,2,1,0},{UR,UF,BL,UB,DR,DF,FL,DB,FR,UL,DL,BR},{0,0,0,0,0,0,0,0,0,0,0,0}},
  {{URF,UFL,UBR,DRB,DFR,DLF,ULB,DBL},{0,0,1,2,0,0,2,1},{UR,UF,UL,BR,DR,DF,DL,BL,FR,FL,UB,DB},{0,0,0,1,0,0,0,1,0,0,1,1}},
};

struct Cube {
  int cp[8]; int co[8]; int ep[12]; int eo[12];
  Cube() { reset(); }
  void reset() {
    for (int i = 0; i < 8; i++) { cp[i] = i; co[i] = 0; }
    for (int i = 0; i < 12; i++) { ep[i] = i; eo[i] = 0; }
  }
  void cornerMultiply(const CubieMove &m) {
    int ncp[8], nco[8];
    for (int to = 0; to < 8; to++) {
      int from = m.cp[to];
      ncp[to] = cp[from];
      nco[to] = (co[from] + m.co[to]) % 3;
    }
    memcpy(cp, ncp, sizeof cp); memcpy(co, nco, sizeof co);
  }
  void edgeMultiply(const CubieMove &m) {
    int nep[12], neo[12];
    for (int to = 0; to < 12; to++) {
      int from = m.ep[to];
      nep[to] = ep[from];
      neo[to] = (eo[from] + m.eo[to]) % 2;
    }
    memcpy(ep, nep, sizeof ep); memcpy(eo, neo, sizeof eo);
  }
  void turn(int move) {
    const CubieMove &face = BASIC[move / 3];
    int times = (move % 3) + 1;
    for (int k = 0; k < times; k++) { cornerMultiply(face); edgeMultiply(face); }
  }
  Cube inverse() const {
    Cube inv;
    for (int i = 0; i < 8; i++) { inv.cp[cp[i]] = i; inv.co[cp[i]] = (3 - co[i]) % 3; }
    for (int i = 0; i < 12; i++) { inv.ep[ep[i]] = i; inv.eo[ep[i]] = eo[i]; }
    return inv;
  }
};

static const char *FACES = "URFDLB";
static int fl(const char *face, int n) { return 9 * (int)(strchr(FACES, face[0]) - FACES) + n - 1; }

static const int CORNER_FACELET[8][3] = {
  {fl("U",9), fl("R",1), fl("F",3)}, {fl("U",7), fl("F",1), fl("L",3)},
  {fl("U",1), fl("L",1), fl("B",3)}, {fl("U",3), fl("B",1), fl("R",3)},
  {fl("D",3), fl("F",9), fl("R",7)}, {fl("D",1), fl("L",9), fl("F",7)},
  {fl("D",7), fl("B",9), fl("L",7)}, {fl("D",9), fl("R",9), fl("B",7)},
};
static const int EDGE_FACELET[12][2] = {
  {fl("U",6), fl("R",2)}, {fl("U",8), fl("F",2)}, {fl("U",4), fl("L",2)}, {fl("U",2), fl("B",2)},
  {fl("D",6), fl("R",8)}, {fl("D",2), fl("F",8)}, {fl("D",4), fl("L",8)}, {fl("D",8), fl("B",8)},
  {fl("F",6), fl("R",4)}, {fl("F",4), fl("L",6)}, {fl("B",6), fl("L",4)}, {fl("B",4), fl("R",6)},
};
static const char *CORNER_COLOR[8] = {"URF","UFL","ULB","UBR","DFR","DLF","DBL","DRB"};
static const char *EDGE_COLOR[12] = {"UR","UF","UL","UB","DR","DF","DL","DB","FR","FL","BL","BR"};

static std::string toFacelets(const Cube &c) {
  std::string out(54, '?');
  for (int i = 0; i < 6; i++) out[9*i+4] = FACES[i];
  for (int i = 0; i < 8; i++)
    for (int n = 0; n < 3; n++) out[CORNER_FACELET[i][(n + c.co[i]) % 3]] = CORNER_COLOR[c.cp[i]][n];
  for (int i = 0; i < 12; i++)
    for (int n = 0; n < 2; n++) out[EDGE_FACELET[i][(n + c.eo[i]) % 2]] = EDGE_COLOR[c.ep[i]][n];
  return out;
}

static bool fromFacelets(const std::string &s, Cube &c) {
  if (s.size() != 54) return false;
  for (char ch : s) if (!strchr(FACES, ch)) return false;
  for (int i = 0; i < 6; i++) if (s[9*i+4] != FACES[i]) return false;
  c.reset();
  bool seenC[8] = {};
  for (int i = 0; i < 8; i++) {
    int ori = 0;
    while (ori < 3 && s[CORNER_FACELET[i][ori]] != 'U' && s[CORNER_FACELET[i][ori]] != 'D') ori++;
    if (ori == 3) return false;
    char c0 = s[CORNER_FACELET[i][ori]], c1 = s[CORNER_FACELET[i][(ori+1)%3]], c2 = s[CORNER_FACELET[i][(ori+2)%3]];
    int j = -1;
    for (int k = 0; k < 8; k++)
      if (CORNER_COLOR[k][0]==c0 && CORNER_COLOR[k][1]==c1 && CORNER_COLOR[k][2]==c2) { j = k; break; }
    if (j < 0 || seenC[j]) return false;
    seenC[j] = true; c.cp[i] = j; c.co[i] = ori;
  }
  bool seenE[12] = {};
  for (int i = 0; i < 12; i++) {
    char a = s[EDGE_FACELET[i][0]], b = s[EDGE_FACELET[i][1]];
    int j = -1, o = 0;
    for (int k = 0; k < 12; k++)
      if (EDGE_COLOR[k][0]==a && EDGE_COLOR[k][1]==b) { j = k; break; }
    if (j < 0) {
      for (int k = 0; k < 12; k++)
        if (EDGE_COLOR[k][0]==b && EDGE_COLOR[k][1]==a) { j = k; break; }
      o = 1;
    }
    if (j < 0 || seenE[j]) return false;
    seenE[j] = true; c.ep[i] = j; c.eo[i] = o;
  }
  return toFacelets(c) == s;
}

// ------------------------------------------------------------------ coordinates
static const int N_TWIST = 2187, N_FLIP = 2048, N_FRtoBR = 11880;
static const int N_SLICE1 = 495, N_SLICE2 = 24;
static const int N_URFtoDLF = 20160, N_URtoDF = 20160, N_URtoUL = 1320, N_UBtoDF = 1320;

static int cnk(int n, int k) {
  if (n < k) return 0;
  if (k > n / 2) k = n - k;
  int s = 1;
  for (int i = n, j = 1; i != n - k; i--, j++) { s *= i; s /= j; }
  return s;
}
static int factorial(int n) { int r = 1; for (int i = 2; i <= n; i++) r *= i; return r; }
static void rotateLeft(int *a, int l, int r) { int t = a[l]; for (int i = l; i < r; i++) a[i] = a[i+1]; a[r] = t; }
static void rotateRight(int *a, int l, int r) { int t = a[r]; for (int i = r; i > l; i--) a[i] = a[i-1]; a[l] = t; }

struct PermCoord {
  bool corners; int start; int end; bool fromEnd;
  int span; int maxB; int maxAll;
  PermCoord(bool c, int s, int e, bool fe = false)
      : corners(c), start(s), end(e), fromEnd(fe), span(e - s), maxB(factorial(e - s + 1)), maxAll(c ? 7 : 11) {}
  int *permOf(Cube &c) const { return corners ? c.cp : c.ep; }
  void set(Cube &cube, int index) const {
    int our[12];
    for (int i = 0; i <= span; i++) our[i] = i + start;
    int b = index % maxB;
    int a = index / maxB;
    int *perm = permOf(cube);
    for (int i = 0; i <= maxAll; i++) perm[i] = -1;
    for (int j = 1; j <= span; j++) {
      int k = b % (j + 1);
      b /= (j + 1);
      while (k-- > 0) rotateRight(our, 0, j);
    }
    int x = span;
    if (fromEnd) {
      for (int j = 0; j <= maxAll; j++) {
        int cc = cnk(maxAll - j, x + 1);
        if (a - cc >= 0) { perm[j] = our[span - x]; a -= cc; x--; }
      }
    } else {
      for (int j = maxAll; j >= 0; j--) {
        int cc = cnk(j, x + 1);
        if (a - cc >= 0) { perm[j] = our[x]; a -= cc; x--; }
      }
    }
  }
  int get(const Cube &cube) const {
    const int *perm = corners ? cube.cp : cube.ep;
    int our[12];
    for (int i = 0; i <= span; i++) our[i] = -1;
    int a = 0, b = 0, x = 0;
    if (fromEnd) {
      for (int j = maxAll; j >= 0; j--) {
        if (start <= perm[j] && perm[j] <= end) { a += cnk(maxAll - j, x + 1); our[span - x] = perm[j]; x++; }
      }
    } else {
      for (int j = 0; j <= maxAll; j++) {
        if (start <= perm[j] && perm[j] <= end) { a += cnk(j, x + 1); our[x] = perm[j]; x++; }
      }
    }
    for (int j = span; j >= 0; j--) {
      int k = 0;
      while (our[j] != start + j) { rotateLeft(our, 0, j); k++; }
      b = (j + 1) * b + k;
    }
    return a * maxB + b;
  }
};

static const PermCoord COORD_URFtoDLF(true, 0, 5);
static const PermCoord COORD_URtoUL(false, 0, 2);
static const PermCoord COORD_UBtoDF(false, 3, 5);
static const PermCoord COORD_URtoDF(false, 0, 5);
static const PermCoord COORD_FRtoBR(false, 8, 11, true);

static void setTwist(Cube &cube, int twist) {
  int parity = 0;
  for (int i = 6; i >= 0; i--) { int ori = twist % 3; twist /= 3; cube.co[i] = ori; parity += ori; }
  cube.co[7] = (3 - (parity % 3)) % 3;
}
static int getTwist(const Cube &cube) { int v = 0; for (int i = 0; i <= 6; i++) v = 3 * v + cube.co[i]; return v; }
static void setFlip(Cube &cube, int flip) {
  int parity = 0;
  for (int i = 10; i >= 0; i--) { int ori = flip % 2; flip /= 2; cube.eo[i] = ori; parity += ori; }
  cube.eo[11] = (2 - (parity % 2)) % 2;
}
static int getFlip(const Cube &cube) { int v = 0; for (int i = 0; i <= 10; i++) v = 2 * v + cube.eo[i]; return v; }

static int cornerParity(const Cube &cube) {
  int s = 0;
  for (int i = 7; i >= 1; i--) for (int j = i - 1; j >= 0; j--) if (cube.cp[j] > cube.cp[i]) s++;
  return s % 2;
}

static const int PARITY_MOVE[2][18] = {
  {1,0,1,1,0,1,1,0,1,1,0,1,1,0,1,1,0,1},
  {0,1,0,0,1,0,0,1,0,0,1,0,0,1,0,0,1,0},
};
static const int MOVES2[10] = {0, 1, 2, 4, 7, 9, 10, 11, 13, 16};
static uint8_t IN_MOVES2[18];
static int NEXT1[7][18], NEXT1N[7];
static int NEXT2[7][10], NEXT2N[7];

static void initNext() {
  for (int m : MOVES2) IN_MOVES2[m] = 1;
  for (int last = 0; last < 7; last++) {
    int n = 0;
    for (int face = 0; face < 6; face++)
      if (last == 6 || (face != last && face != last - 3))
        for (int p = 0; p < 3; p++) NEXT1[last][n++] = face * 3 + p;
    NEXT1N[last] = n;
    n = 0;
    for (int m : MOVES2) {
      int f = m / 3;
      if (last == 6 || (f != last && f != last - 3)) NEXT2[last][n++] = m;
    }
    NEXT2N[last] = n;
  }
}

// ------------------------------------------------------------------ tables
struct Tables {
  std::vector<int32_t> twist, flip, FRtoBR, URFtoDLF, URtoDF, URtoUL, UBtoDF, merge, sliceMove;
  std::vector<uint8_t> sliceTwist, sliceFlip, sliceURFtoDLFParity, sliceURtoDFParity, twistFlip;
};

template <typename SetFn, typename GetFn>
static std::vector<int32_t> moveTable(bool corners, int size, SetFn setFn, GetFn getFn) {
  std::vector<int32_t> table((size_t)size * 18);
  Cube cube;
  for (int i = 0; i < size; i++) {
    setFn(cube, i);
    for (int j = 0; j < 6; j++) {
      for (int k = 0; k < 3; k++) {
        if (corners) cube.cornerMultiply(BASIC[j]); else cube.edgeMultiply(BASIC[j]);
        table[(size_t)i * 18 + j * 3 + k] = getFn(cube);
      }
      if (corners) cube.cornerMultiply(BASIC[j]); else cube.edgeMultiply(BASIC[j]);
    }
  }
  return table;
}

// BFS distance table over `size` states; next(i, m) gives the successor under move m.
template <typename NextFn>
static std::vector<uint8_t> pruningTable(int size, const int *moves, int nMoves, NextFn nextFn) {
  std::vector<uint8_t> table(size, 255);
  std::vector<int32_t> queue(size);
  int head = 0, tail = 0;
  table[0] = 0;
  queue[tail++] = 0;
  while (head < tail) {
    int i = queue[head++];
    uint8_t d = table[i] + 1;
    for (int k = 0; k < nMoves; k++) {
      int j = nextFn(i, moves[k]);
      if (table[j] == 255) { table[j] = d; queue[tail++] = j; }
    }
  }
  return table;
}

static Tables initTables() {
  Tables T;
  T.twist = moveTable(true, N_TWIST, [](Cube &c, int v) { setTwist(c, v); }, [](const Cube &c) { return getTwist(c); });
  T.flip = moveTable(false, N_FLIP, [](Cube &c, int v) { setFlip(c, v); }, [](const Cube &c) { return getFlip(c); });
  T.FRtoBR = moveTable(false, N_FRtoBR, [](Cube &c, int v) { COORD_FRtoBR.set(c, v); }, [](const Cube &c) { return COORD_FRtoBR.get(c); });
  T.URFtoDLF = moveTable(true, N_URFtoDLF, [](Cube &c, int v) { COORD_URFtoDLF.set(c, v); }, [](const Cube &c) { return COORD_URFtoDLF.get(c); });
  T.URtoDF = moveTable(false, N_URtoDF, [](Cube &c, int v) { COORD_URtoDF.set(c, v); }, [](const Cube &c) { return COORD_URtoDF.get(c); });
  T.URtoUL = moveTable(false, N_URtoUL, [](Cube &c, int v) { COORD_URtoUL.set(c, v); }, [](const Cube &c) { return COORD_URtoUL.get(c); });
  T.UBtoDF = moveTable(false, N_UBtoDF, [](Cube &c, int v) { COORD_UBtoDF.set(c, v); }, [](const Cube &c) { return COORD_UBtoDF.get(c); });

  T.merge.assign(336 * 336, 0);
  {
    Cube a, b;
    for (int x = 0; x < 336; x++) {
      for (int y = 0; y < 336; y++) {
        COORD_URtoUL.set(a, x);
        COORD_UBtoDF.set(b, y);
        int v = 0;
        for (int i = 0; i < 8; i++) {
          if (a.ep[i] != -1) {
            if (b.ep[i] != -1) { v = -1; break; }
            b.ep[i] = a.ep[i];
          }
        }
        T.merge[x * 336 + y] = v == -1 ? -1 : COORD_URtoDF.get(b);
      }
    }
  }

  int all[18];
  for (int m = 0; m < 18; m++) all[m] = m;
  const int32_t *tw = T.twist.data(), *fl = T.flip.data(), *fb = T.FRtoBR.data();
  const int32_t *cu = T.URFtoDLF.data(), *eu = T.URtoDF.data();

  T.twistFlip = pruningTable(N_FLIP * N_TWIST, all, 18, [&](int i, int m) {
    int f = i / N_TWIST, t = i % N_TWIST;
    return fl[f * 18 + m] * N_TWIST + tw[t * 18 + m];
  });
  T.sliceTwist = pruningTable(N_SLICE1 * N_TWIST, all, 18, [&](int i, int m) {
    int slice = i % N_SLICE1, t = i / N_SLICE1;
    return tw[t * 18 + m] * N_SLICE1 + fb[slice * 24 * 18 + m] / 24;
  });
  T.sliceFlip = pruningTable(N_SLICE1 * N_FLIP, all, 18, [&](int i, int m) {
    int slice = i % N_SLICE1, f = i / N_SLICE1;
    return fl[f * 18 + m] * N_SLICE1 + fb[slice * 24 * 18 + m] / 24;
  });
  T.sliceURFtoDLFParity = pruningTable(N_SLICE2 * N_URFtoDLF * 2, MOVES2, 10, [&](int i, int m) {
    int parity = i % 2, slice = (i / 2) % N_SLICE2, c = i / 2 / N_SLICE2;
    return (cu[c * 18 + m] * N_SLICE2 + fb[slice * 18 + m]) * 2 + PARITY_MOVE[parity][m];
  });
  T.sliceURtoDFParity = pruningTable(N_SLICE2 * N_URtoDF * 2, MOVES2, 10, [&](int i, int m) {
    int parity = i % 2, slice = (i / 2) % N_SLICE2, c = i / 2 / N_SLICE2;
    return (eu[c * 18 + m] * N_SLICE2 + fb[slice * 18 + m]) * 2 + PARITY_MOVE[parity][m];
  });

  T.sliceMove.assign(N_SLICE1 * 18, 0);
  for (int s = 0; s < N_SLICE1; s++)
    for (int m = 0; m < 18; m++) T.sliceMove[s * 18 + m] = fb[s * 24 * 18 + m] / 24;
  return T;
}

// ------------------------------------------------------------------ search
struct Searcher {
  const Tables &T;
  int64_t nodeBudget;
  int64_t prefixCap;
  int64_t spent = 0;
  bool stop = false;
  bool prefixAbort = false;
  int64_t prefixStart = 0;
  int solvedDepth = 0;
  int bestLen = 23; // only solutions of at most 22 moves are accepted
  std::vector<int> best;

  // root coordinates
  int flip0, twist0, frtobr0, slice0, parity0, urftodlf0, urtoul0, ubtodf0;

  int8_t path[64];
  int8_t candM[64][18];
  int8_t candH[64][18];
  int32_t candA[64][18];
  int32_t candB[64][18];
  int32_t candC[64][18];
  int8_t candD[64][18];

  Searcher(const Tables &t, int64_t budget, int64_t cap) : T(t), nodeBudget(budget), prefixCap(cap) {}

  inline int dist1(int flip, int twist, int slice) const {
    int h = T.sliceFlip[N_SLICE1 * flip + slice];
    int a = T.sliceTwist[N_SLICE1 * twist + slice];
    if (a > h) h = a;
    int b = T.twistFlip[flip * N_TWIST + twist];
    if (b > h) h = b;
    return h;
  }
  inline int dist2(int urtodf, int urftodlf, int frtobr, int parity) const {
    int a = T.sliceURtoDFParity[(N_SLICE2 * urtodf + frtobr) * 2 + parity];
    int b = T.sliceURFtoDLFParity[(N_SLICE2 * urftodlf + frtobr) * 2 + parity];
    return a > b ? a : b;
  }

  void sortCand(int depth, int n) {
    int8_t *M = candM[depth], *H = candH[depth], *D = candD[depth];
    int32_t *A = candA[depth], *B = candB[depth], *C = candC[depth];
    for (int i = 1; i < n; i++) {
      int8_t m = M[i], h = H[i], d = D[i];
      int32_t a = A[i], b = B[i], c = C[i];
      int j = i - 1;
      while (j >= 0 && (H[j] > h || (H[j] == h && M[j] > m))) {
        M[j+1] = M[j]; H[j+1] = H[j]; A[j+1] = A[j]; B[j+1] = B[j]; C[j+1] = C[j]; D[j+1] = D[j];
        j--;
      }
      M[j+1] = m; H[j+1] = h; A[j+1] = a; B[j+1] = b; C[j+1] = c; D[j+1] = d;
    }
  }

  bool phase2(int depth, int togo, int urtodf, int urftodlf, int frtobr, int parity, int last, int dHere) {
    if (++spent > nodeBudget) { stop = true; return false; }
    if (spent - prefixStart > prefixCap) { prefixAbort = true; return false; }
    if (dHere == 0) { solvedDepth = depth; return true; }
    if (togo == 0 || dHere > togo) return false;
    const int *next = NEXT2[last];
    int nNext = NEXT2N[last];
    int8_t *M = candM[depth], *H = candH[depth], *D = candD[depth];
    int32_t *A = candA[depth], *B = candB[depth], *C = candC[depth];
    int n = 0;
    for (int k = 0; k < nNext; k++) {
      int m = next[k];
      int na = T.URtoDF[urtodf * 18 + m];
      int nb = T.URFtoDLF[urftodlf * 18 + m];
      int nc = T.FRtoBR[frtobr * 18 + m];
      int nd = PARITY_MOVE[parity][m];
      int h = dist2(na, nb, nc, nd);
      if (h <= togo - 1) { M[n] = (int8_t)m; H[n] = (int8_t)h; A[n] = na; B[n] = nb; C[n] = nc; D[n] = (int8_t)nd; n++; }
    }
    sortCand(depth, n);
    for (int k = 0; k < n; k++) {
      path[depth] = M[k];
      if (phase2(depth + 1, togo - 1, A[k], B[k], C[k], D[k], M[k] / 3, H[k])) return true;
      if (stop || prefixAbort) return false;
    }
    return false;
  }

  void startPhase2(int d1) {
    int urftodlf = urftodlf0, frtobr = frtobr0, parity = parity0, urtoul = urtoul0, ubtodf = ubtodf0;
    for (int i = 0; i < d1; i++) {
      int m = path[i];
      urftodlf = T.URFtoDLF[urftodlf * 18 + m];
      frtobr = T.FRtoBR[frtobr * 18 + m];
      parity = PARITY_MOVE[parity][m];
      urtoul = T.URtoUL[urtoul * 18 + m];
      ubtodf = T.UBtoDF[ubtodf * 18 + m];
    }
    int urtodf = T.merge[urtoul * 336 + ubtodf];
    if (urtodf < 0) return;
    int togo = bestLen - d1 - 1;
    int dHere = dist2(urtodf, urftodlf, frtobr, parity);
    if (togo < 0 || dHere > togo) return;
    prefixStart = spent;
    prefixAbort = false;
    if (phase2(d1, togo, urtodf, urftodlf, frtobr, parity, d1 == 0 ? 6 : path[d1 - 1] / 3, dHere)) {
      best.assign(path, path + solvedDepth);
      bestLen = solvedDepth;
    }
  }

  void phase1(int depth, int togo, int flip, int twist, int slice, int last) {
    if (++spent > nodeBudget) { stop = true; return; }
    int dHere = dist1(flip, twist, slice);
    if (togo == 0) {
      if (dHere == 0 && (depth == 0 || !IN_MOVES2[path[depth - 1]])) startPhase2(depth);
      return;
    }
    if (dHere > togo) return;
    const int *next = NEXT1[last];
    int nNext = NEXT1N[last];
    int8_t *M = candM[depth], *H = candH[depth], *D = candD[depth];
    int32_t *A = candA[depth], *B = candB[depth], *C = candC[depth];
    int n = 0;
    for (int k = 0; k < nNext; k++) {
      int m = next[k];
      int nf = T.flip[flip * 18 + m];
      int nt = T.twist[twist * 18 + m];
      int ns = T.sliceMove[slice * 18 + m];
      int h = dist1(nf, nt, ns);
      if (h <= togo - 1) { M[n] = (int8_t)m; H[n] = (int8_t)h; A[n] = nf; B[n] = nt; C[n] = ns; n++; }
    }
    (void)D;
    sortCand(depth, n);
    for (int k = 0; k < n; k++) {
      path[depth] = M[k];
      phase1(depth + 1, togo - 1, A[k], B[k], C[k], M[k] / 3);
      if (stop) return;
    }
  }

  // Faithful JS search: d1 increasing from lower bound, capped phase2.
  void run(const Cube &cube) {
    flip0 = getFlip(cube);
    twist0 = getTwist(cube);
    frtobr0 = COORD_FRtoBR.get(cube);
    slice0 = frtobr0 / 24;
    parity0 = cornerParity(cube);
    urftodlf0 = COORD_URFtoDLF.get(cube);
    urtoul0 = COORD_URtoUL.get(cube);
    ubtodf0 = COORD_UBtoDF.get(cube);
    int d1min = dist1(flip0, twist0, slice0);
    for (int d1 = d1min; d1 < bestLen && !stop; d1++) {
      phase1(0, d1, flip0, twist0, slice0, 6);
      if (bestLen <= d1min) break;
    }
  }
};

static std::vector<int> invertMoves(const std::vector<int> &moves) {
  std::vector<int> out;
  for (int i = (int)moves.size() - 1; i >= 0; i--) {
    int m = moves[i];
    int face = m / 3, power = m % 3;
    out.push_back(face * 3 + (power == 1 ? 1 : 2 - power));
  }
  return out;
}

struct SolveOut { std::vector<int> moves; bool found = false; int64_t nodes = 0; };

// Mode 0/1: faithful algorithm, budget split fwd/inverse.
static SolveOut solveFaithful(const Tables &T, const Cube &cube, int64_t budget, int64_t cap) {
  int64_t half = budget / 2;
  Searcher fwd(T, half, cap);
  fwd.run(cube);
  Searcher inv(T, budget - half, cap);
  inv.run(cube.inverse());
  SolveOut out;
  out.nodes = std::min(fwd.spent, half) + std::min(inv.spent, budget - half);
  if (!fwd.best.empty() || fwd.bestLen < 23) { out.moves = fwd.best; out.found = fwd.bestLen < 23; }
  if (inv.bestLen < 23) {
    std::vector<int> im = invertMoves(inv.best);
    if (!out.found || (int)im.size() < (int)out.moves.size()) { out.moves = im; out.found = true; }
  }
  return out;
}

// Mode 2: incumbent via faithful search on 10% budget, then improvement passes.
// Each pass: one direction (alternating fwd/inverse) with exact phase2 (no prefix cap)
// and bestLen seeded to the incumbent length, so only strictly shorter solutions win.
static SolveOut solveImprove(const Tables &T, const Cube &cube, int64_t budget) {
  int64_t first = budget / 10;
  SolveOut out = solveFaithful(T, cube, first, 30000);
  int64_t used = out.nodes;
  if (!out.found) { // no incumbent: spend the rest faithfully
    SolveOut rest = solveFaithful(T, cube, budget - used, 30000);
    rest.nodes += used;
    return rest;
  }
  int bestLen = (int)out.moves.size();
  Cube invCube = cube.inverse();
  int turn = 0;
  while (used < budget && bestLen > 0) {
    int64_t slice = (budget - used) / 2;
    if (slice < 1000000) slice = budget - used;
    bool useInv = (turn++ % 2 == 1);
    Searcher s(T, slice, INT64_MAX / 4);
    s.bestLen = bestLen; // accept only strictly shorter
    s.run(useInv ? invCube : cube);
    used += std::min(s.spent, slice);
    if (s.bestLen < bestLen) {
      bestLen = s.bestLen;
      out.moves = useInv ? invertMoves(s.best) : s.best;
      out.found = true;
    }
    if (s.spent <= slice && s.bestLen >= bestLen && !s.stop) {
      // exhausted search space at this bound in this direction; one more direction, then done
      if (turn >= 2) break;
    }
  }
  out.nodes = used;
  return out;
}

static std::string moveName(int m) {
  static const char *suf[3] = {"", "2", "'"};
  return std::string(1, FACES[m / 3]) + suf[m % 3];
}

int main(int argc, char **argv) {
  int64_t budget = argc > 1 ? atoll(argv[1]) : 3000000;
  int mode = argc > 2 ? atoi(argv[2]) : 0;
  int64_t cap = argc > 3 ? atoll(argv[3]) : 30000;
  initNext();
  Tables T = initTables();
  std::string line;
  int64_t totalNodes = 0;
  while (std::getline(std::cin, line)) {
    // trim whitespace
    size_t b = line.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) continue;
    size_t e = line.find_last_not_of(" \t\r\n");
    line = line.substr(b, e - b + 1);
    Cube cube;
    if (!fromFacelets(line, cube)) { std::cout << "INVALID\n"; continue; }
    SolveOut out = (mode == 2) ? solveImprove(T, cube, budget) : solveFaithful(T, cube, budget, cap);
    totalNodes += out.nodes;
    if (!out.found) { std::cout << "\n"; continue; }
    for (size_t i = 0; i < out.moves.size(); i++) {
      if (i) std::cout << ' ';
      std::cout << moveName(out.moves[i]);
    }
    std::cout << "\n";
  }
  std::fprintf(stderr, "nodes=%lld\n", (long long)totalNodes);
  return 0;
}
