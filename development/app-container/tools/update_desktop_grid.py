"""Upgrade the current shell scene to six native application tiles per page.

Preserves the existing camera, settings, network and transfer scenes. Idempotent;
does not regenerate those screens from the older desktop-only scene generator.
"""
from pathlib import Path
import json

ROOT=Path(__file__).resolve().parents[3]
SCENE=ROOT/'projects/mosaico_shell/components/app_shell/ui/main.json'


def ensure_pager(objects):
    index=next(i for i,o in enumerate(objects) if o.get('name')=='next_app')
    pager=objects[index]
    if pager['type']=='container':return
    for o in objects:
        if o.get('parent')==index:o['hidden']=True
    pager.update(type='container',x=204,y=426,w=106,h=36)
    pager.pop('callback',None)
    button=len(objects)
    objects.append(dict(type='button',parent=index,x=0,y=0,w=106,h=36,callback='next_app',bg_color='#EAECE6',radius=10))
    objects.append(dict(type='label',parent=button,x=0,y=0,w=106,h=36,text='下一页 ›',font_size=18,text_align='center',fg_color='#141615'))


def main():
    scene=json.loads(SCENE.read_text());objects=scene['objects']
    if any(o.get('name')=='app_tile1' for o in objects):
        ensure_pager(objects)
        SCENE.write_text(json.dumps(scene,ensure_ascii=False,indent=2)+'\n');return
    def find(name):return next(i for i,o in enumerate(objects) if o.get('name')==name)
    home=find('home');tile=find('mirror_installed');label=find('mirror_name')
    old_icon={i for i,o in enumerate(objects) if o.get('parent')==tile and o.get('type')!='button'}
    # Retain indices for other scenes while hiding the obsolete shared icon.
    for i in old_icon:objects[i]['hidden']=True
    def add(kind,parent,x,y,w,h,**kw):
        objects.append(dict(type=kind,parent=parent,x=x,y=y,w=w,h=h,**kw));return len(objects)-1
    def box(parent,x,y,w,h,**kw):return add('container',parent,x,y,w,h,**kw)
    def icon(parent,index,kind):
        group=box(parent,0,0,88,88,name=f'icon{index}_{kind}',bind=f'icon{index}_{kind}',bind_target='visible',hidden=True)
        white='#FAFAF7';black='#141615'
        def stroke(x,y,w,h,r=0):return box(group,x,y,w,h,bg_color=black,border_color=white,border_width=3,radius=r)
        if kind=='camera':
            stroke(16,28,56,39,8);stroke(28,21,22,11,3)
            stroke(31,34,28,28,14)
            box(group,40,43,10,10,bg_color=white,radius=5)
            box(group,60,34,5,5,bg_color=white,radius=2)
        elif kind=='mirror':
            stroke(18,24,45,32,4);stroke(52,39,18,29,4)
            box(group,29,64,17,3,bg_color=white)
        else:
            for x,y in [(25,25),(48,25),(25,48),(48,48)]:stroke(x,y,15,15,3)
    for i in range(6):
        x=36+(i%3)*144;y=140+(i//3)*140
        if i==0:
            objects[tile].update(x=x,y=y)
            objects[label].update(x=x-24,y=y+90,w=136)
            objects[find('selected_name')].update(w=136,font_size=20,text_align='center')
            parent=tile
        else:
            parent=box(home,x,y,88,88,name=f'app_tile{i}',bind=f'app_tile{i}',bind_target='visible',hidden=True)
            add('button',parent,0,0,88,88,name=f'open_app{i}',callback=f'open_app{i}',radius=18,bg_color='#141615')
            lab=box(home,x-24,y+90,136,35,name=f'app_label{i}',bind=f'app_label{i}',bind_target='visible',hidden=True)
            add('label',lab,0,0,136,35,text='',font_size=20,fg_color='#141615',text_align='center',
                name=f'app_name{i}',bind=f'app_name{i}',font_charset='映屏光影相机abcdefghijklmnopqrstuvwxyz0123456789_')
        for kind in ('camera','mirror','generic'):icon(parent,i,kind)
    next_button=find('next_app');objects[next_button].update(x=204,y=426,w=106,h=36)
    for o in objects:
        if o.get('parent')==next_button:o.update(w=106,h=36,text='下一页 ›',font_size=18)
    objects[find('app_count')]['w']=176
    ensure_pager(objects)
    SCENE.write_text(json.dumps(scene,ensure_ascii=False,indent=2)+'\n')


if __name__=='__main__':main()
