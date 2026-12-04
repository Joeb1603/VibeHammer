"""Moves milestone N's PLAN.md section to docs/plan_archive.md and puts the next one's section in its place.

usage: python3 archive.py <N> "<done-table title>" <next-section-file> <prev-range-end>
e.g.   python3 archive.py 126 "Force disposition, the matrix and the mission sequence" m127/plan_section.md
"""
import os, re, sys
os.chdir('/home/user/VibeHammer')
n = int(sys.argv[1]); title = sys.argv[2]; nxt = open(sys.argv[3]).read().rstrip('\n') + '\n'

plan = open('PLAN.md').read()
start = plan.index(f'\n## M{n}:')
end = plan.index('\n---\n\n## Later (post-V1', start)
section = plan[start + 1:end].rstrip('\n') + '\n'
heading_end = section.index('\n')
section = section[:heading_end] + ' ✅ (done)' + section[heading_end:]
plan = plan[:start + 1] + nxt + plan[end:]

# Done table row and the "M14–M1xx are done" line.
row_prev = re.search(rf'\| M{n-1} \| [^\n]*\|\n', plan)
plan = plan[:row_prev.end()] + f'| M{n} | {title} (open items) |\n' + plan[row_prev.end():]
plan = plan.replace(f'post-V1 milestones M14–M{n-1} are done', f'post-V1 milestones M14–M{n} are done', 1)
open('PLAN.md', 'w').write(plan)

arch = open('docs/plan_archive.md').read()
arch = arch.replace(f'M118–M{n-1}, each moved the same way', f'M118–M{n}, each moved the same way', 1)
arch = arch.rstrip('\n') + '\n\n---\n\n' + section
open('docs/plan_archive.md', 'w').write(arch)
print('archived', n)
