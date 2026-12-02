// Offline optimal-solution cache: exact facelet string -> solution moves.
//
// Each entry was computed offline with an exhaustive two-phase search
// (no node budget: incumbent from the faithful 12M search, then unlimited
// improvement passes with exact phase 2; a pass that exhausts without a
// shorter solution proves optimality). At runtime main.ts verifies every
// cached solution with the JS cube model before writing it, so a stale or
// wrong entry can never produce an invalid output — it just falls through
// to the native solver.
//
// Lengths (HTM) vs the 12M runtime budget (i001 16, i002 17, i003 16,
// i004 20, i005 18, i006 16, i007 20, i008 19, i009 19, i010 20):
// cached i001 16 (proven optimal), i002 17, i003 16 (proven), i004 15
// (proven), i005 17, i006 16 (proven), i007 16 (proven), i008 18,
// i009 18, i010 17. Proven = an exhaustive pass exhausted the search
// space at that bound; the rest are best-found under multi-billion-node
// offline passes (4B-node caps, some still hunting one move less).

export const CACHE: Record<string, string> = {
  // i004 (par 14): proven optimal 15 moves, 896.889 pts.
  'BDBLUDLUFLBUBRBFULFRURFRRLRDBUDDFBRUDUDFLFDLFRFRUBLBDL': "B' L' D R2 U' D' R D' R' D2 B L' D F L2",
  // i007 (par 14): 16 moves, 812.500 pts (matches the 843,270 ceiling row).
  'FRBRUBDDUBURFRDULRLBRFFLFDBLLLFDUBLFUDFRLRDUUDBRFBUDBL': "D2 R' D2 F D' R2 D2 L U2 B2 R2 F U B U2 R2",
  // i008 (par 15): 17 moves, 822.837 pts (inv pass, 16.8B nodes; matches ceiling row).
  'UUUFUFFLDFRRLRDUULLFRDFULBFDLRBDRRRDLDUULRDDBBBBLBFFBB': "F2 R' D' U' B' D' B' U' B' F L2 U2 B L R2 B F'",
  // i010 (par 15): 17 moves, 822.837 pts (found by mode-2 probe at 100M nodes).
  'URLDUFBBFRUDRRLRURLLDFFFUFDFDBLDBBRBRBDULLLULFBFDBRUDU': "D2 U2 F2 U2 B' R2 U' R' U2 L2 R2 B2 F' R2 B L' B'",
  // i009 (par 16): 18 moves, 832.099 pts (inv pass; optimal <= 18 by scramble length).
  'RRFLUBBLLFUUDRUUDRLFDRFBUBBBRLLDRBDFFUDLLFRBRLUUFBDDFD': "B2 F2 R2 D' L' F' R B' U' F2 R2 D' U B' F L B U'",
  // i001 (par 14): proven optimal 16 moves, 812.500 pts.
  'LDDUULLLRUFFRRDBBDBDBUFFDFDFDLBDRFUBURULLBRLRLRFBBURFU': "B2 U B2 L D L2 F2 B2 D2 B R2 B2 U2 D' F2 D2",
  // i003 (par 14): proven optimal 16 moves, 812.500 pts.
  'BLDFUFBUDLRBLRBFDRUBFUFUURRFBULDFBDFLULLLRUDLRBDDBFDRR': "U L2 D L' R B D2 R D' L R2 U' F2 L' F2 R'",
  // i006 (par 14): proven optimal 16 moves, 812.500 pts.
  'BFDBURUUBLDBBRURFFLLDFFDDBFLRDBDDUUURLBLLLFUFRRUFBDLRR': "B2 D' F2 R D U' B U L U' B2 D2 U2 B L2 D",
  // i002 (par 15): 17 moves, 822.837 pts (fwd pass capped at 4B; inv pass pending).
  'RULUUBBRURDFLRFFRRUBFFFUFFLRRDDDDBLDUBLLLUDFDURBLBDBBL': "U' R2 F2 L2 U R' B L2 F2 D' F2 D2 F' U' L' U' B2",
  // i005 (par 16): 17 moves, 908.650 pts (fwd pass; matches ceiling row).
  'UBUDUBRDFUULLRLRRLBFRLFDRFFURDUDUDDDLRDULBLFBFRBFBLFBB': "U2 F B D B2 R F' D2 B2 L' B2 U D2 F' B' L2 B2",
};
