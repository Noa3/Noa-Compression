import glob,os,subprocess,tempfile,zstandard,numpy as np,multiprocessing as mp
Z=zstandard.ZstdCompressor(level=19)
def h0(a):
    c=np.bincount(a,minlength=256).astype(float);c=c[c>0];n=c.sum()
    return -(c*np.log2(c/n)).sum()/8
def h1(a):
    # order-1 conditional entropy with adaptive-ish cost: static counts + 2 bytes/ used context-symbol pair as table cost
    if len(a)<2:return len(a)
    pair=a[:-1].astype(np.int64)*256+a[1:]
    c=np.bincount(pair,minlength=65536).reshape(256,256).astype(float)
    rs=c.sum(1,keepdims=True);m=c>0
    H=-(c[m]*np.log2((c/np.maximum(rs,1))[m])).sum()/8
    return H+1.5*m.sum()   # table cost approx
def one(f):
    d=tempfile.mkdtemp(dir='/tmp/xf')
    subprocess.run(['/tmp/build/xform_bc7',f,d+'/p'],check=True,env=dict(os.environ,V='i'))
    z=e0=e1=e01=0
    for p in glob.glob(d+'/p.*'):
        a=np.fromfile(p,dtype=np.uint8); os.remove(p)
        zz=len(Z.compress(a.tobytes())); z+=zz
        x0=h0(a)+256*1.0 if len(a)>2000 else len(a); x1=h1(a) if len(a)>2000 else len(a)
        e0+=x0;e1+=x1;e01+=min(x0,x1)
    return os.path.getsize(f),z,e0,e1,e01
fs=[f for f in sorted(glob.glob('/tmp/corpus/bin/*.bc7')) if not os.path.basename(f).startswith('x.')]
with mp.Pool(3) as p: R=p.map(one,fs)
raw=sum(r[0] for r in R)
print('zstd19 %.1f%%  static order0 (+table) %.1f%%  order1 static %.1f%%  best-of per stream %.1f%%'%tuple(100*sum(r[i] for r in R)/raw for i in (1,2,3,4)))
