#!/usr/bin/env python3
# The drive model of neutrino's cdvdman_emu (src/cdvdman_read.c), in the same
# integer steps, on a trace and its replay on a real drive (see ../../SEEK.md):
#
#   model.py <replay log> cd|dvd <trace> [layer1 start]
#
# prints the model's time against the measured one, for the reads the drive
# had in its read-ahead buffer ("thru") and the ones it had to seek for.
import sys, re
rep, media, trf = sys.argv[1], sys.argv[2], sys.argv[3]; L1 = int(sys.argv[4]) if len(sys.argv)>4 else 0
cd = media=='cd'
def icbrt(x):
    r=int(round(x**(1/3)))
    while r**3>x: r-=1
    while (r+1)**3<=x: r+=1
    return r
def ll(l): return l-L1 if L1 and l>=L1 else l
def usps(l):
    l=ll(l)
    return max(304632214//(208952+l),667) if cd else max(1233648652//(1313495+l),370)
def seek(a,b):
    c4=icbrt(abs(ll(a)-ll(b))*64)
    u = 14900+4406*c4//4 if cd else 59000+2004*c4//4
    if L1 and ((a>=L1)!=(b>=L1)): u+=50000
    return u
RES = 11000 if cd else 30000
meas=[tuple(map(int,re.match(r'P (\d+) (\d+) (\d+) (\d+)',l).groups()[1:])) for l in open(rep) if l.startswith('P ')]
tr=[tuple(map(int,l.split()[:3])) for l in open(trf)]
t=0; nxt=0; last=0; started=False; out=[]; fs=0; base=0; paused=False
for (lsn,n,gap),(ml,mn,mus) in zip(tr,meas):
    t+=gap; cps=usps(lsn); buf=base
    if started and not paused and t>fs:
        more=int((t-fs)/cps)
        if buf+more>=32: buf=32; paused=True
        else: buf+=more
    if (started and nxt<=lsn<nxt+32) or (not cd and last==1 and lsn+1==nxt):
        need=lsn-nxt+n; kind='thru'
        if need<=buf: tot=0; base=buf-need; fs=t
        else:
            tot=(need-buf)*cps+(RES if paused else 0); base=0; paused=False; fs=t+tot
    else:
        frm=nxt+buf if started else 0
        tot=seek(frm,lsn)+n*cps; kind='seek'; base=0; paused=False; fs=t+tot
    tot=max(tot,1160+44*n) # at least the time to get them from the drive's buffer
    started=True; nxt=lsn+n; last=n
    out.append((kind,tot,mus)); t+=tot
for k in ('thru','seek'):
    s=[o for o in out if o[0]==k]
    print("%s: %d reads, model %.2f s, measured %.2f s"%(k,len(s),sum(o[1] for o in s)/1e6,sum(o[2] for o in s)/1e6))
print("all: model %.2f s, measured %.2f s"%(sum(o[1] for o in out)/1e6,sum(o[2] for o in out)/1e6))
