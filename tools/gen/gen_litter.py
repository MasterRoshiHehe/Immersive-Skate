#!/usr/bin/env python3
"""Makes src/litter_table.inl: the game's small litter with the box of every loose piece.

  gen_litter.py pieces.tsv > src/litter_table.inl

pieces.tsv has one model per line: name <TAB> number of bones <TAB> "bone,x0,y0,z0,x1,y1,z1;..." in model space
(metres). It is read off the models' .glb files (vicerpf convert, one .zft at a time): every vertex counts for the bone
with the most weight on it, and glTF's (x, y, z) is the game's (x, -z, y).

A model is litter when none of its pieces is higher than 0.37 m, nor longer than 0.8 m unless it lies flat (0.2 m).
When its pieces lie more than 0.6 m apart in all it is a pile, whose pieces break off one by one; otherwise it is one
thing (a cup with its straw, a chips bag with the bones that bend it) and moves as one."""
import sys

from gen_skate_entity_bounds import name64

models = []
for line in open(sys.argv[1]):
    n, _, ps = line.rstrip('\n').split('\t')
    if 'dispenser' in n or 'display' in n or '_metadata' in n: continue
    q=[(int(p.split(',')[0]),[float(v) for v in p.split(',')[1:]]) for p in ps.split(';') if p]
    if not q: continue
    ln=lambda v:max(v[3]-v[0],v[4]-v[1]); h=lambda v:v[5]-v[2]
    if any(h(v)>.37 or (ln(v)>.8 and h(v)>.2) for _,v in q): continue
    u=[min(v[k] for _,v in q) for k in range(3)]+[max(v[k] for _,v in q) for k in range(3,6)]
    scatter=len(q)>1 and ln(u)>.6
    if not scatter:
        if h(u)>.37: continue
        q=[(q[0][0],u)]
    models.append((name64(n),n,scatter,q))
models.sort()
o=['// Made by tools/gen/gen_litter.py from the game\'s own models (GTA VI 1.0.2.1): cups, cans, bottles, wrappers, chips','// bags and the litter piles, with the box of each loose piece in model space (mm). A pile is one model whose pieces','// hang on their own bones and break off one by one.','','inline constexpr Piece kPieces[] = {']
i = 0
mo = []
for k,n,s,q in models:
    o.append('    '+' '.join('{%d, {%s}, {%s}},'%(b,', '.join('%d'%round(v[c]*1000) for c in range(3)),', '.join('%d'%round(v[c]*1000) for c in range(3,6))) for b,v in q)+'  // '+n[8:])
    mo.append('    {0x%016Xull, %d, %d, %s, "%s"},'%(k,i,len(q),'true' if s else 'false',n)); i+=len(q)
o+=['};','','inline constexpr Model kModels[] = {  // sorted by key']+mo+['};','']
print('\n'.join(o), end='')
