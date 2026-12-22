# Stacks the parts in draw order at their traced places, to check the cut before rigging.
import json,subprocess,sys
order="skirt torso hand_right arm_right arm_left hair_left hair_right collar brooch face mouth eye_left eye_right brow_left brow_right hair_front crown".split()
p=json.load(open('parts.json')); cmd=['ffmpeg','-y','-loglevel','error','-f','lavfi','-i','color=0xb9a6e0:s=1420x1380']; f='';last='0'
for n in order: cmd+=['-i',f'images/{n}.png']
for i,n in enumerate(order,1): f+=f"[{last}][{i}]overlay={p[n]['x']}:{p[n]['y']}[v{i}];"; last=f'v{i}'
subprocess.run(cmd+['-filter_complex',f[:-1],'-map',f'[{last}]','-frames:v','1',sys.argv[1]],check=True)
