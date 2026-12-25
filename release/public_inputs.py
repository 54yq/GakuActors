"""Create a procedural offline test mannequin. No game, preset or capture inputs."""
import argparse
import json
from math import sin, cos, radians
from pathlib import Path


def mannequin():
    points = {}
    for name, height, depth in [('Hips',.94,.014),('Spine',1.01,.014),('Spine1',1.095,.014),
                               ('Spine2',1.175,.014),('Neck',1.32,-.016),('Head',1.37,-.016),
                               ('Head_Hair',1.37,-.016)]:
        points[name] = (0,height,depth)
    for side, sign in [('Left',-1),('Right',1)]:
        def joint(name,x,y,z):
            points[side+name]=(sign*x,y,z)
        for name,x in [('Shoulder',.016),('Arm',.112),('ForeArm',.323),('Hand',.529)]:
            joint(name,x,1.265,-.022)
            if name!='Shoulder':
                joint(name+'_H',x,1.265,-.022)
            if name in ('Arm','ForeArm'):
                joint(name+'_Roll_H',x+.1,1.265,-.022)
                for i,dx in enumerate((.07,.15),1):
                    joint(name+'Sleeve%d_S'%i,x+dx,1.25,-.022)
                for tag in ('L','R','LSide','RSide'):
                    joint(name+tag+'Ribbon1_S',x+.15,1.24,-.022)
        for digit,x,y,z,l in [('Index',.603,1.274,-.004,.028),('Middle',.602,1.277,-.019,.032),
                              ('Ring',.600,1.274,-.033,.028),('Pinky',.595,1.269,-.047,.024)]:
            for i,t in enumerate((0,1,1.55),1):
                joint('Hand'+digit+str(i),x+t*l,y,z)
        for i,t in enumerate((0,1,1.8),1):
            joint('HandThumb'+str(i),.551+.024*t,1.253-.014*t,-.003+.016*t)
        for name,y,z in [('UpLeg',.88,.002),('Leg',.513,-.003),('Foot',.096,-.030),('ToeBase',.036,.077)]:
            joint(name,.072,y,z)
            if name in ('Leg','UpLeg'):
                joint(name+'_H',.072,y,z)
                joint(name+'Skin2_S',.072,y-.18,z)
        joint('UpLeg_Roll_H',.072,.70,0)
        joint('Bust1_S',.065,1.17,.09)
        for panel,angle in [('Front',22.5),('FrontSide',67.5),('BackSide',112.5),('Back',157.5)]:
            for i in range(1,5):
                radius=.13+.026*i
                joint(panel+'Skirt%d_S'%i,radius*sin(radians(angle)),1.015-.068*i,radius*cos(radians(angle)))
        for loc in ('','Front','Side','Back','FrontSide','BackSide'):
            for i in range(1,4):
                joint(loc+'Hair%d_S'%i,.115,1.52-.075*i,-.12 if 'Back' in loc else .05)
                if i<3:
                    joint(loc+'DHair%d_S'%i,.10,1.48-.08*i,-.09)
    for loc in ('Front','FrontLeft','FrontRight','Back','Left','Right'):
        for i in range(1,4):
            x=-.06 if 'Left' in loc else .06 if 'Right' in loc else 0
            points['Center'+loc+'Hair%d_S'%i]=(x,1.55-.067*i,.09 if 'Front' in loc else -.13)
    return points


def inputs(root):
    kit=root/'Import'
    kit.mkdir(exist_ok=True,parents=True)
    points=mannequin()
    for path,scale in [(root/'ExternalReference.json',.98),(kit/'target.json',1.)]:
        table={name:[1,0,0,0,0,1,0,0,0,0,1,0,-x*scale,-y*scale,-z*scale,1]
               for name,(x,y,z) in points.items()}
        path.write_text(json.dumps(table),encoding='ascii')
    for index,angle in enumerate((18,52)):
        with (kit/f'pose-{index}.jsonl').open('w',encoding='ascii') as out:
            for name,(x,y,z) in points.items():
                theta=0
                if name.startswith(('LeftArm','RightArm','LeftHand','RightHand','LeftForeArm','RightForeArm')):
                    side=1 if x>0 else -1
                    theta=-side*radians(angle)
                    dx,dy=x-side*.112,y-1.265
                    x=side*.112+dx*cos(theta)-dy*sin(theta)
                    y=1.265+dx*sin(theta)+dy*cos(theta)
                out.write(json.dumps([name,x,y,z,0,0,sin(theta/2),cos(theta/2),1,1,1])+'\n')
    # Exercise one-frame openings, sustained vowels and return to neutral.
    clips=[]
    for vowel in range(1,34):
        weights=[0]*8+list(range(500,10001,500))+[10000]*8+[None]+[10000]*8+list(range(9500,-1,-500))+[0]*8
        trace=[]
        for i,value in enumerate(weights):
            row=[i,1667,0,0]
            if value is not None:
                row += [vowel,value] if value else [2,10000]
            trace.append(row)
        clips.append({'trace':trace})
    (kit/'replay.json').write_text(json.dumps(clips),encoding='ascii')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('desktop',type=Path)
    inputs(parser.parse_args().desktop)
