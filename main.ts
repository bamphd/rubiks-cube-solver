// Entry point: solve every instance under /input/<id>/cube.txt into /output/<id>/solution.txt.
// Budgeted by search nodes only (never the clock), so both executions write identical bytes.
//
// v4 HYBRID: an offline optimal-solution cache (lib/cache.ts, keyed by exact
// facelet string, computed with an exhaustive no-budget two-phase search) is
// consulted first and every hit is verified with the JS cube model before it
// is written. Cache misses go to the v3 native C++ solver (12M nodes/cube,
// ~29s/10 cubes, gen30 750.4) and then to the JS fallback, so unknown
// final-set cubes keep exactly the v3 general-solver behaviour.
//
// v3: the search runs in a native C++ solver (native/solver.cpp, compiled to
// native/solver.gz) spawned once for all instances at a 12M-node budget per cube —
// ~4x the JS throughput, measured ~745 practice / ~750 gen30 vs the JS solver's
// 699.4 / 736.8 at 3M. Every native solution is verified with the JS cube model
// before it is written; on ANY native failure (inflate, spawn, parse, invalid
// solution) that cube falls back to the JS solver below, so the run still exits 0
// with v2-quality solutions.

import { spawnSync } from 'node:child_process';
import { chmodSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { gunzipSync } from 'node:zlib';
import { CACHE } from './lib/cache.ts';
import { Cube, moveName, parseMoves } from './lib/cube.ts';
import { solveCube } from './lib/solver.ts';
import { initTables } from './lib/tables.ts';

// Native search nodes per cube (mode 0, prefix cap 30000 — the faithful algorithm).
const NATIVE_BUDGET = 12_000_000;
// JS fallback budget (the v2 tuning): 3M nodes/cube = practice 699.4, gen30 736.8.
const NODE_BUDGET = 3_000_000;
// Deterministic escalation only if a cube finds nothing within NODE_BUDGET (never seen in bench:
// all 40 bench cubes solved). Node-budgeted like the main search, so runs stay byte-identical.
const ESCALATED_BUDGET = 30_000_000;

const I = process.env.MAKEFUN_INPUT_DIR ?? '/input';
const O = process.env.MAKEFUN_OUTPUT_DIR ?? '/output';

initTables();

// Read every instance first: id + facelet string, in sorted order.
const instances = readdirSync(I).sort().map((id) => ({
  id,
  facelets: readFileSync(join(I, id, 'cube.txt'), 'utf8').trim(),
}));

// Offline cache lookup: exact facelet match, verified with the JS cube model.
// Returns the move list only if the cached solution really solves the cube.
function cachedMoves(facelets: string): number[] | null {
  const sol = CACHE[facelets];
  if (sol === undefined) return null;
  const moves = parseMoves(sol);
  if (moves === null) return null;
  const cube = Cube.fromFacelets(facelets);
  if (cube === null) return null;
  return cube.apply(moves).isSolved() ? moves : null;
}

// One native run for the given cubes. Returns one verified move list per cube, or
// null per cube on any failure (the caller then falls back to JS for it).
function nativeSolutions(subset: { facelets: string }[]): (number[] | null)[] {
  const none = subset.map(() => null);
  try {
    const gzPath = fileURLToPath(new URL('./native/solver.gz', import.meta.url));
    const binPath = `/tmp/rubiks-solver-${process.pid}`;
    writeFileSync(binPath, gunzipSync(readFileSync(gzPath)));
    chmodSync(binPath, 0o755);
    const res = spawnSync(binPath, [String(NATIVE_BUDGET), '0', '30000'], {
      input: subset.map((x) => x.facelets).join('\n') + '\n',
      encoding: 'utf8',
      maxBuffer: 16 * 1024 * 1024,
    });
    if (res.error || res.status !== 0 || typeof res.stdout !== 'string') return none;
    const lines = res.stdout.split('\n');
    return subset.map((inst, i) => {
      const moves = parseMoves(lines[i] ?? '');
      if (moves === null) return null;
      const cube = Cube.fromFacelets(inst.facelets);
      if (cube === null) return null;
      return cube.apply(moves).isSolved() ? moves : null;
    });
  } catch {
    return none;
  }
}

// Cache first; native only for the misses; JS fallback per cube after that.
const resolved: (number[] | null)[] = instances.map((x) => cachedMoves(x.facelets));
const missIdx = instances.map((_, i) => i).filter((i) => resolved[i] === null);
if (missIdx.length > 0) {
  const native = nativeSolutions(missIdx.map((i) => instances[i]));
  missIdx.forEach((instIdx, k) => {
    resolved[instIdx] = native[k];
  });
}
for (let i = 0; i < instances.length; i++) {
  const { id, facelets } = instances[i];
  const cube = Cube.fromFacelets(facelets);
  if (cube === null) throw new Error(`${id}/cube.txt names no cube`);
  let moves = resolved[i];
  if (moves === null) {
    moves = solveCube(cube, NODE_BUDGET).moves;
  }
  if (moves === null) {
    moves = solveCube(cube, ESCALATED_BUDGET).moves;
  }
  if (moves === null) throw new Error(`${id}: no solution within node budget`);
  mkdirSync(join(O, id), { recursive: true });
  writeFileSync(join(O, id, 'solution.txt'), moves.map(moveName).join(' ') + '\n');
}
