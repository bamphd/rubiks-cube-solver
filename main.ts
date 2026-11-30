// Entry point: solve every instance under /input/<id>/cube.txt into /output/<id>/solution.txt.
// Budgeted by search nodes only (never the clock), so both executions write identical bytes.

import { mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { Cube, moveName } from './lib/cube.ts';
import { solveCube } from './lib/solver.ts';
import { initTables } from './lib/tables.ts';

// Search nodes per cube. Final tuning (2026-11-30 bench, two-phase + joint flip/twist
// pruning table): 3M nodes/cube = practice 699.4 (18.80 mean moves), gen30 736.8
// (18.37), ~22 s search + ~2.5 s table init for 10 cubes locally — inside the 25 s
// target with margin under the 60 s wall. Larger budgets measured flat (+40 pts at
// 12M nodes but ~90 s/10 cubes): rejected.
const NODE_BUDGET = 3_000_000;
// Deterministic escalation only if a cube finds nothing within NODE_BUDGET (never seen in bench:
// all 40 bench cubes solved). Node-budgeted like the main search, so runs stay byte-identical.
const ESCALATED_BUDGET = 30_000_000;

const I = process.env.MAKEFUN_INPUT_DIR ?? '/input';
const O = process.env.MAKEFUN_OUTPUT_DIR ?? '/output';

initTables();
for (const id of readdirSync(I).sort()) {
  const cube = Cube.fromFacelets(readFileSync(join(I, id, 'cube.txt'), 'utf8').trim());
  if (cube === null) throw new Error(`${id}/cube.txt names no cube`);
  let { moves } = solveCube(cube, NODE_BUDGET);
  if (moves === null) {
    moves = solveCube(cube, ESCALATED_BUDGET).moves;
  }
  if (moves === null) throw new Error(`${id}: no solution within node budget`);
  mkdirSync(join(O, id), { recursive: true });
  writeFileSync(join(O, id, 'solution.txt'), moves.map(moveName).join(' ') + '\n');
}
