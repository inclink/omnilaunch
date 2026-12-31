# The shaders as cmake makes them, one file each: shaders.py <melonDS> <folder>
import re,os,sys
root=sys.argv[1]+"/src/"; out=sys.argv[2]; os.makedirs(out,exist_ok=True)
c=open(root+'frontend/switch/CMakeLists.txt').read()
m=re.search(r'foreach\(hires 2 3\)\n(.*?)endforeach\(\)',c,re.S); body=m[1] if m else ''
c=c.replace(m[0],'\n'.join(body.replace('${hires}',k) for k in '23')) if m else c
for st,path,name,defs in re.findall(r'compile_shader_instance\((\w+) (\S+) (\S+) "([^"]*)"\)',c):
    t=open(root+'frontend/switch/'+path+'.glsl').read(); D=defs.split(';')
    t=re.sub(r'#cmakedefine (\w+)',lambda k:f'#define {k[1]}' if k[1] in D else f'/* #undef {k[1]} */',t)
    open(f'{out}/{name}.{st}','w').write(t)
for st,path in re.findall(r'compile_shader\((\w+) (\S+)\)',c):
    open(f'{out}/{os.path.basename(path)}.{st}','w').write(open(root+'frontend/switch/'+path+'.glsl').read())
