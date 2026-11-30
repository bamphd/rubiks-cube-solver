// Two-phase search. Phase 1 (IDA* over flip/twist/slice) enumerates prefixes into the subgroup
// <U,D,R2,F2,L2,B2> by increasing depth; for each prefix, a bounded phase-2 DFS (over corner/edge
// perm, slice, parity) looks for any completion that beats the incumbent. The shortest total wins.
// The whole search is cut off by node budgets only — never the clock — so results are byte-identical
// across executions. Each phase-2 attempt gets a per-prefix node cap (proving one prefix optimal is
// expensive; trying more prefixes finds shorter totals sooner), and the budget is split between the
// cube and its inverse (different search trees, same optimal length). Candidate moves are ordered by
// child heuristic (ties by move number); child coordinates are computed once per node and passed
// down. Phase-1 ordering uses small 1-D projection distances (cache-friendly); pruning always uses
// the full combined tables.

import { Cube } from './cube.ts';
import {
  COORD,
  IN_MOVES2,
  NEXT1,
  NEXT2,
  N_SLICE1,
  N_SLICE2,
  N_TWIST,
  PARITY_MOVE,
  cornerParity,
  initTables,
  type Tables,
} from './tables.ts';

export interface SolveResult {
  moves: number[] | null;
  nodes: number;
}

// Tunable (benchmarked): nodes allowed per phase-2 prefix attempt.
const PREFIX_CAP = 30_000;

function invertMoves(moves: number[]): number[] {
  const out: number[] = [];
  for (let i = moves.length - 1; i >= 0; i--) {
    const m = moves[i];
    const face = (m / 3) | 0;
    const power = m % 3;
    out.push(face * 3 + (power === 1 ? 1 : 2 - power));
  }
  return out;
}

function search(T: Tables, cube: Cube, nodeBudget: number): SolveResult {
  const flip0 = COORD.flip.get(cube);
  const twist0 = COORD.twist.get(cube);
  const frtobr0 = COORD.FRtoBR.get(cube);
  const slice0 = (frtobr0 / 24) | 0;
  const parity0 = cornerParity(cube);
  const urftodlf0 = COORD.URFtoDLF.get(cube);
  const urtoul0 = COORD.URtoUL.get(cube);
  const ubtodf0 = COORD.UBtoDF.get(cube);

  const tFlip = T.flip;
  const tTwist = T.twist;
  const tFRtoBR = T.FRtoBR;
  const tURFtoDLF = T.URFtoDLF;
  const tURtoDF = T.URtoDF;
  const tURtoUL = T.URtoUL;
  const tUBtoDF = T.UBtoDF;
  const tSliceFlip = T.sliceFlip;
  const tSliceTwist = T.sliceTwist;
  const tTwistFlip = T.twistFlip;
  const tSliceURtoDFParity = T.sliceURtoDFParity;
  const tSliceURFtoDLFParity = T.sliceURFtoDLFParity;
  const tSliceMove = T.sliceMove;
  const dist1 = (flip: number, twist: number, slice: number): number => {
    let h = tSliceFlip[N_SLICE1 * flip + slice];
    const a = tSliceTwist[N_SLICE1 * twist + slice];
    if (a > h) h = a;
    const b = tTwistFlip[flip * N_TWIST + twist];
    if (b > h) h = b;
    return h;
  };
  const dist2 = (urtodf: number, urftodlf: number, frtobr: number, parity: number): number => {
    const a = tSliceURtoDFParity[(N_SLICE2 * urtodf + frtobr) * 2 + parity];
    const b = tSliceURFtoDLFParity[(N_SLICE2 * urftodlf + frtobr) * 2 + parity];
    return a > b ? a : b;
  };

  const path = new Int8Array(64);
  const candM: Int8Array[] = Array.from({ length: 64 }, () => new Int8Array(18));
  const candH: Int8Array[] = Array.from({ length: 64 }, () => new Int8Array(18));
  const candA: Int32Array[] = Array.from({ length: 64 }, () => new Int32Array(18));
  const candB: Int32Array[] = Array.from({ length: 64 }, () => new Int32Array(18));
  const candC: Int32Array[] = Array.from({ length: 64 }, () => new Int32Array(18));
  const candD: Int8Array[] = Array.from({ length: 64 }, () => new Int8Array(18));

  let best: number[] | null = null;
  let bestLen = 23; // only solutions of at most 22 moves are accepted
  let spent = 0;
  let stop = false;
  let prefixAbort = false;
  let prefixStart = 0;
  let solvedDepth = 0;

  function sortCand(depth: number, n: number): void {
    const M = candM[depth];
    const H = candH[depth];
    const A = candA[depth];
    const B = candB[depth];
    const C = candC[depth];
    const D = candD[depth];
    for (let i = 1; i < n; i++) {
      const m = M[i];
      const h = H[i];
      const a = A[i];
      const b = B[i];
      const c = C[i];
      const d = D[i];
      let j = i - 1;
      while (j >= 0 && (H[j] > h || (H[j] === h && M[j] > m))) {
        M[j + 1] = M[j];
        H[j + 1] = H[j];
        A[j + 1] = A[j];
        B[j + 1] = B[j];
        C[j + 1] = C[j];
        D[j + 1] = D[j];
        j--;
      }
      M[j + 1] = m;
      H[j + 1] = h;
      A[j + 1] = a;
      B[j + 1] = b;
      C[j + 1] = c;
      D[j + 1] = d;
    }
  }

  function phase2(depth: number, togo: number, urtodf: number, urftodlf: number, frtobr: number, parity: number, last: number, dHere: number): boolean {
    if (++spent > nodeBudget) {
      stop = true;
      return false;
    }
    if (spent - prefixStart > PREFIX_CAP) {
      prefixAbort = true;
      return false;
    }
    if (dHere === 0) {
      solvedDepth = depth;
      return true;
    }
    if (togo === 0 || dHere > togo) return false;
    const next = NEXT2[last];
    const M = candM[depth];
    const H = candH[depth];
    const A = candA[depth];
    const B = candB[depth];
    const C = candC[depth];
    const D = candD[depth];
    let n = 0;
    for (let k = 0; k < next.length; k++) {
      const m = next[k];
      const na = tURtoDF[urtodf * 18 + m];
      const nb = tURFtoDLF[urftodlf * 18 + m];
      const nc = tFRtoBR[frtobr * 18 + m];
      const nd = PARITY_MOVE[parity][m];
      const h = dist2(na, nb, nc, nd);
      if (h <= togo - 1) {
        M[n] = m;
        H[n] = h;
        A[n] = na;
        B[n] = nb;
        C[n] = nc;
        D[n] = nd;
        n++;
      }
    }
    sortCand(depth, n);
    for (let k = 0; k < n; k++) {
      path[depth] = M[k];
      if (phase2(depth + 1, togo - 1, A[k], B[k], C[k], D[k], (M[k] / 3) | 0, H[k])) return true;
      if (stop || prefixAbort) return false;
    }
    return false;
  }

  function startPhase2(d1: number): void {
    let urftodlf = urftodlf0;
    let frtobr = frtobr0;
    let parity = parity0;
    let urtoul = urtoul0;
    let ubtodf = ubtodf0;
    for (let i = 0; i < d1; i++) {
      const m = path[i];
      urftodlf = tURFtoDLF[urftodlf * 18 + m];
      frtobr = tFRtoBR[frtobr * 18 + m];
      parity = PARITY_MOVE[parity][m];
      urtoul = tURtoUL[urtoul * 18 + m];
      ubtodf = tUBtoDF[ubtodf * 18 + m];
    }
    const urtodf = T.merge[urtoul * 336 + ubtodf];
    if (urtodf < 0) return;
    const togo = bestLen - d1 - 1;
    const dHere = dist2(urtodf, urftodlf, frtobr, parity);
    if (togo < 0 || dHere > togo) return;
    prefixStart = spent;
    prefixAbort = false;
    if (phase2(d1, togo, urtodf, urftodlf, frtobr, parity, d1 === 0 ? 6 : (path[d1 - 1] / 3) | 0, dHere)) {
      best = Array.from(path.subarray(0, solvedDepth));
      bestLen = solvedDepth;
    }
  }

  function phase1(depth: number, togo: number, flip: number, twist: number, slice: number, last: number): void {
    if (++spent > nodeBudget) {
      stop = true;
      return;
    }
    const dHere = dist1(flip, twist, slice);
    if (togo === 0) {
      if (dHere === 0 && (depth === 0 || !IN_MOVES2[path[depth - 1]])) startPhase2(depth);
      return;
    }
    if (dHere > togo) return;
    const next = NEXT1[last];
    const M = candM[depth];
    const H = candH[depth];
    const A = candA[depth];
    const B = candB[depth];
    const C = candC[depth];
    const D = candD[depth];
    let n = 0;
    for (let k = 0; k < next.length; k++) {
      const m = next[k];
      const nf = tFlip[flip * 18 + m];
      const nt = tTwist[twist * 18 + m];
      const ns = tSliceMove[slice * 18 + m];
      const h = dist1(nf, nt, ns);
      if (h <= togo - 1) {
        M[n] = m;
        H[n] = h;
        A[n] = nf;
        B[n] = nt;
        C[n] = ns;
        n++;
      }
    }
    sortCand(depth, n);
    for (let k = 0; k < n; k++) {
      path[depth] = M[k];
      phase1(depth + 1, togo - 1, A[k], B[k], C[k], (M[k] / 3) | 0);
      if (stop) return;
    }
  }

  const d1min = dist1(flip0, twist0, slice0);
  for (let d1 = d1min; d1 < bestLen && !stop; d1++) {
    phase1(0, d1, flip0, twist0, slice0, 6);
    if (bestLen <= d1min) break;
  }
  return { moves: best, nodes: Math.min(spent, nodeBudget) };
}

/** Shortest solution found for `cube` within `nodeBudget` search nodes, split over cube and inverse. */
export function solveCube(cube: Cube, nodeBudget: number): SolveResult {
  const T = initTables();
  const half = Math.floor(nodeBudget / 2);
  const fwd = search(T, cube, half);
  const inv = search(T, cube.inverse(), nodeBudget - half);
  const invMoves = inv.moves ? invertMoves(inv.moves) : null;
  let moves = fwd.moves;
  if (invMoves && (!moves || invMoves.length < moves.length)) moves = invMoves;
  return { moves, nodes: fwd.nodes + inv.nodes };
}
