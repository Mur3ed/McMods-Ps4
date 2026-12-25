# Convierte los 4 videos de los temas (Overworld/Nether/Aether/End) en app/Media/bg_*.bin (RGB565 640x360, 10 fps, bucle sin corte).
# Uso: edita SRC (ruta de cada .mp4 y brillo) y ejecuta: python3 tools/convert_videos.py   (necesita ffmpeg, numpy)
import subprocess, numpy as np, struct, sys
W,H,FPS,N,K=640,360,10,80,10
SRC={"overworld":("183550",0.54),"nether":("183551",0.78),"aether":("183552",0.46),"end":("183553",0.72)}
bayer=np.array([[0,8,2,10],[12,4,14,6],[3,11,1,9],[15,7,13,5]],dtype=np.float32)/16.0-0.5
def conv(name,fn,gain):
    cmd=["ffmpeg","-v","error","-i",f"{fn}.mp4","-vf",f"fps={FPS},scale={W}:{H}:flags=lanczos","-frames:v",str(N),"-f","rawvideo","-pix_fmt","rgb24","-"]
    raw=subprocess.run(cmd,capture_output=True,check=True).stdout
    fr=np.frombuffer(raw,dtype=np.uint8).reshape(-1,H,W,3).astype(np.float32)
    assert len(fr)==N,len(fr)
    L=N-K
    out=[]
    for i in range(L):
        if i<K:
            a=i/K  # 0..1 : empieza en el futuro s[L+i] y termina en s[i]
            f=a*fr[i]+(1-a)*fr[L+i]
        else: f=fr[i]
        out.append(f)
    yy,xx=np.mgrid[0:H,0:W]
    dth=bayer[yy%4,xx%4][...,None]
    ramp=np.ones(H,dtype=np.float32)
    top=int(H*0.16); bot=int(H*0.34)
    ramp[:top]=np.linspace(0.82,1.0,top)
    ramp[H-bot:]=np.linspace(1.0,0.5,bot)
    ramp=ramp[:,None,None]
    buf=bytearray(struct.pack("<4sHHHH4x",b"MCBG",W,H,L,FPS))
    for f in out:
        g=f*gain*ramp
        q=np.empty_like(g)
        q[...,0]=np.clip(np.round((g[...,0]+dth[...,0]*8.2)/255*31),0,31)
        q[...,1]=np.clip(np.round((g[...,1]+dth[...,0]*4.0)/255*63),0,63)
        q[...,2]=np.clip(np.round((g[...,2]+dth[...,0]*8.2)/255*31),0,31)
        v=(q[...,0].astype(np.uint16)<<11)|(q[...,1].astype(np.uint16)<<5)|q[...,2].astype(np.uint16)
        buf+=v.astype("<u2").tobytes()
    open(f"app/Media/bg_{name}.bin","wb").write(buf)
    print(name,len(buf)//1024//1024,"MB",L,"frames")
for n,(fn,g) in SRC.items(): conv(n,fn,g)
