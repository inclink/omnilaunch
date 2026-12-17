# Sonidos originales de cartucho (entra / sale), hechos por síntesis: se pueden publicar.
# Escribe tres pares y una muestra en la carpeta O.
import numpy as np, wave, os
from scipy.signal import butter, sosfilt
R=44100; rng=np.random.default_rng(7); O='/mnt/user-data/outputs'
def buf(d): return np.zeros(int(R*d))
def put(b,x,t,g=1):
    i=int(t*R); n=min(len(x),len(b)-i); b[i:i+n]+=g*x[:n]
def band(x,lo,hi): return sosfilt(butter(2,[lo,hi],'band',fs=R,output='sos'),x)
def modes(fs,d=0.2):
    t=np.arange(int(R*d))/R; y=0
    for f,a,tau in fs: y=y+a*np.sin(2*np.pi*f*t)*np.exp(-t/tau)
    y[:22]*=np.linspace(0,1,22); y[-900:]*=np.linspace(1,0,900); return y
def tick(lo,hi,tau,d=0.05):
    t=np.arange(int(R*d))/R; x=band(rng.standard_normal(len(t)),lo,hi)*np.exp(-t/tau); return x/np.abs(x).max()
def slide(d,f0,f1,shape):
    n=int(R*d); x=rng.standard_normal(n); u=np.linspace(0,1,n)
    a,b=band(x,f0*.6,f0*1.7),band(x,f1*.6,f1*1.7); y=a*(1-u)+b*u
    grain=1+.35*np.interp(np.arange(n),np.arange(0,n,180),rng.standard_normal(len(range(0,n,180))))
    y=y*grain*shape(u); return y/np.abs(y).max()
def clack(body,bright):   # plastic against plastic, with the weight of the console
    y=modes([(165*body,.9,.030),(310*body,.6,.022),(1250,.35*bright,.010),(2300,.32*bright,.007),(3900,.22*bright,.005)])
    put(y,tick(2500,9000,.0022),0,.55*bright); return y
def save(name,b,peak=-6.5):
    b=sosfilt(butter(2,60,'high',fs=R,output='sos'),b); n=int(.012*R); b[-n:]*=np.linspace(1,0,n)**2
    b=b/np.abs(b).max()*10**(peak/20)
    w=wave.open(f'{O}/{name}.wav','wb'); w.setparams((1,2,R,0,'NONE','')); w.writeframes((b*32767).round().astype('<i2').tobytes()); w.close()
    e=[int(20*np.log10(np.sqrt((b[i:i+882]**2).mean())+1e-6)) for i in range(0,len(b),882)]; print(name,round(len(b)/R,3),e)
up=lambda u:(.25+.75*u)*np.minimum(1,u*12); down=lambda u:np.minimum(1,u*18)*(1-u)**1.4
# 1 real: roza, encaja y hace clic
b=buf(.30); put(b,slide(.085,2200,3800,up),0,.42); put(b,clack(1,1),.085,1); put(b,tick(3000,8000,.0018),.118,.38); put(b,modes([(2700,.3,.006),(240,.3,.02)]),.118,.8); save('1-real-entra',b)
b=buf(.28); put(b,clack(1.25,.9),0,.62); put(b,tick(3000,9000,.002),.034,.45); put(b,modes([(420,.35,.016),(2500,.22,.006)]),.034,.8); put(b,slide(.15,3800,2000,down),.045,.45); save('1-real-sale',b)
# 2 suave: mas grave y redondo, sin brillo
b=buf(.32); put(b,slide(.09,1200,1900,up),0,.2); put(b,clack(.85,.4),.09,1); put(b,modes([(520,.25,.030),(780,.12,.022)]),.09); save('2-suave-entra',b)
b=buf(.28); put(b,clack(1.15,.35),0,.7); put(b,slide(.16,2000,1100,down),.02,.22); save('2-suave-sale',b)
# 3 con tono: el clic de antes y dos notas cortas; suben al entrar, bajan al salir
def note(f): return modes([(f,.30,.070),(2*f,.07,.035),(3*f,.025,.02)],.36)
b=buf(.48); put(b,slide(.06,2000,3400,up),0,.13); put(b,clack(1,.75),.06,.9); put(b,note(784),.075,.75); put(b,note(1175),.145,.85); save('3-tono-entra',b)
b=buf(.44); put(b,clack(1.2,.7),0,.65); put(b,note(1175),.01,.65); put(b,note(784),.08,.7); put(b,slide(.12,3200,1800,down),.03,.10); save('3-tono-sale',b)
# demo: cada par seguido
out=[]
for n in ('1-real','2-suave','3-tono'):
    for k in ('entra','sale'):
        w=wave.open(f'{O}/{n}-{k}.wav'); out+=[np.frombuffer(w.readframes(w.getnframes()),'<i2'),np.zeros(int(R*.7),'<i2')]
    out.append(np.zeros(int(R*.6),'<i2'))
w=wave.open(f'{O}/escuchar-todos.wav','wb'); w.setparams((1,2,R,0,'NONE','')); w.writeframes(np.concatenate(out).tobytes()); w.close()
