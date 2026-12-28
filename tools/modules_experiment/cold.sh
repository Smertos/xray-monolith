# cold.sh <build dir> [target]: cold build, prints wall, cpu, busy cores
B=/root/w/b/$1; T=${2:-all}; cd $B; ninja -t clean >/dev/null 2>&1; find . -name '*.pcm' -delete; find . -name '*.gcm' -delete; rm -f .ninja_deps .ninja_log; sync
s=$(date +%s.%N); r0=$(cat /proc/uptime)
bash -c "time ninja -j4 $T >/tmp/cold.log 2>&1" 2>/tmp/t.txt; tail -1 /tmp/cold.log | grep -E "FAILED|stopped"
python3 - "$1" <<'P'
import re,sys
t=open('/tmp/t.txt').read(); f=lambda k:(lambda m:int(m[1])*60+float(m[2]))(re.search(k+r'\s+(\d+)m([\d.]+)s',t))
r,u,s=f('real'),f('user'),f('sys'); print(f'{sys.argv[1]:14} wall {r:6.1f}  cpu {u+s:6.1f}  busy {(u+s)/r:.2f} of 4',flush=True)
P
