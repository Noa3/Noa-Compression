import json,glob,os,struct,numpy as np,sys
CT={5120:np.int8,5121:np.uint8,5122:np.int16,5123:np.uint16,5125:np.uint32,5126:np.float32}
NC={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}
def acc(g,bins,i):
    a=g['accessors'][i];bv=g['bufferViews'][a['bufferView']]
    b=bins[bv['buffer']];dt=np.dtype(CT[a['componentType']]);n=NC[a['type']]
    off=bv.get('byteOffset',0)+a.get('byteOffset',0);stride=bv.get('byteStride',dt.itemsize*n)
    cnt=a['count']
    if stride==dt.itemsize*n: arr=np.frombuffer(b,dtype=dt,count=cnt*n,offset=off).reshape(cnt,n)
    else:
        arr=np.stack([np.frombuffer(b,dtype=dt,count=n,offset=off+k*stride) for k in range(cnt)])
    arr=arr.astype(np.float64) if dt==np.float32 else arr
    return arr
def oct(nrm):
    nrm=nrm/np.maximum(np.linalg.norm(nrm,axis=1,keepdims=True),1e-12)
    d=np.abs(nrm).sum(1,keepdims=True);p=nrm[:,:2]/d
    neg=nrm[:,2]<0
    q=p.copy();q[neg]=(1-np.abs(p[neg][:,::-1]))*np.sign(p[neg])
    return np.clip(np.round(q*32767),-32767,32767).astype(np.int16).view(np.uint16)
k=0
for f in sorted(glob.glob('/tmp/meshes/*/*.gltf')):
    g=json.load(open(f));d=os.path.dirname(f)
    bins=[open(os.path.join(d,b['uri']),'rb').read() for b in g['buffers']]
    for mi,m in enumerate(g['meshes']):
        for pi,p in enumerate(m['primitives']):
            at=p['attributes']
            if 'POSITION' not in at or 'indices' not in p or p.get('mode',4)!=4:continue
            pos=acc(g,bins,at['POSITION']).astype(np.float32)
            nor=oct(acc(g,bins,at['NORMAL'])) if 'NORMAL' in at else np.zeros((len(pos),2),np.uint16)
            uv=acc(g,bins,at['TEXCOORD_0']).astype(np.float32) if 'TEXCOORD_0' in at else np.zeros((len(pos),2),np.float32)
            idx=acc(g,bins,p['indices']).ravel().astype(np.uint32)
            if len(idx)<300:continue
            vb=np.zeros(len(pos),dtype=[('p','<f4',3),('n','<u2',2),('uv','<f4',2)])
            vb['p']=pos;vb['n']=nor;vb['uv']=uv
            base=f'/tmp/meshbin/{os.path.basename(d)}_{mi}_{pi}'
            vb.tofile(base+'.vtx');idx.tofile(base+'.idx32');k+=1
print(k,'primitives')
