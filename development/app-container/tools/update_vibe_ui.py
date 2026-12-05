"""Apply the confirmed Vibe palette/layout to the existing container and camera.

Scene bindings, connection flows and App storage remain with their owners.
"""
import json
import shutil
from pathlib import Path

ROOT=Path(__file__).resolve().parents[3]
BG,CARD,RAISED,TEXT,MUTED,ORANGE='#090A0B','#191B1D','#272A2D','#F3F4F2','#B2B7BA','#FF6439'

def camera_scene():
    objects=[]
    def add(kind,parent,x,y,w,h,**kw):
        objects.append(dict(type=kind,parent=parent,x=x,y=y,w=w,h=h,**kw));return len(objects)-1
    def box(parent,x,y,w,h,color=BG,**kw):return add('container',parent,x,y,w,h,bg_color=color,**kw)
    def group(parent,name,hidden=False):return add('container',parent,0,0,480,480,name=name,bind=name,bind_target='visible',hidden=hidden)
    def label(parent,x,y,w,h,value,size=20,name=None,color=TEXT,**kw):
        if name:kw.update(name=name,bind=name)
        return add('label',parent,x,y,w,h,text=value,font_size=size,fg_color=color,**kw)
    def button(parent,x,y,w,h,title,action,primary=False,name=None):
        i=add('button',parent,x,y,w,h,callback=action,bg_color=TEXT if primary else RAISED,radius=min(20,h//2),**({'name':name} if name else {}))
        if title=='‹':add('image',i,(w-32)//2,(h-32)//2,32,32,image='assets/back-32-white.png')
        elif title:label(i,0,0,w,h,title,22,color=BG if primary else TEXT,text_align='center')
        return i
    video=group(-1,'video_visible')
    objects[video]['bg_color']='#000000'
    viewport=add('container',video,0,84,480,291,clip_children=True)
    add('image',viewport,0,-84,480,480,name='video_canvas',bind='video_canvas',image='video-placeholder.png',codec='auto')
    box(video,0,0,480,84)
    button(video,12,14,56,56,'‹','return_home',name='video_return_home')
    controls=group(video,'camera_controls')
    label(controls,84,24,150,44,'相机',26)
    button(controls,355,14,113,56,'翻转','camera_facing')
    flash=button(controls,239,14,104,56,'','camera_flash',name='camera_flash')
    for enabled in (False,True):
        name='flash_on' if enabled else 'flash_off'
        g=add('container',flash,0,0,104,56,name=name,bind=name,bind_target='visible',hidden=enabled)
        # Pixel lightning glyph avoids adding a full symbol font to the ELF.
        for row,(x,w) in enumerate(((24,8),(21,9),(18,10),(15,11),(12,19),(20,9),(18,9),(16,8),(14,7))):
            box(g,x,10+row*4,w,4,ORANGE if enabled else MUTED)
        label(g,43,0,61,56,'开' if enabled else '关',20,color=ORANGE if enabled else TEXT,text_align='center')
    box(controls,0,354,480,126)
    label(controls,0,360,164,32,'预计可拍 0 张',20,'camera_capacity',text_align='center',font_charset='预计可拍 0123456789 张')
    label(controls,316,360,164,32,'原色',20,'camera_filter',text_align='center',font_charset='原色黑白富士 CC莱卡经典')
    label(controls,164,360,152,32,'准备拍照',14,'camera_status',text_align='center',font_charset='准备拍照照片已保存空间不足写入失败相机不可用 请重试传输未开启')
    button(controls,20,403,126,56,'回看','camera_previous')
    shot=button(controls,204,395,72,72,'','camera_shutter',True)
    objects[shot]['radius']=36
    box(shot,6,6,60,60,TEXT,radius=30,border_width=2,border_color=BG)
    button(controls,334,403,126,56,'滤镜','camera_filter_next')
    review=group(video,'photo_review',True)
    box(review,0,0,480,480,name='review_blank',bind='review_blank',bind_target='visible')
    box(review,0,0,480,84);box(review,0,375,480,105)
    button(review,12,14,56,56,'‹','review_back')
    label(review,88,24,120,44,'回看',26)
    label(review,210,24,130,44,'0 / 0',20,'review_count',text_align='center',color=MUTED,font_charset='0123456789 /')
    delete=button(review,355,14,113,56,'删除','review_delete',name='review_delete')
    objects[delete].update(bind='review_delete',bind_target='visible',hidden=True)
    label(review,16,380,448,30,'暂无照片',18,'review_status',text_align='center',color=MUTED,font_charset='IMG_0123456789-.jpg暂无照片读取失败')
    button(review,16,415,137,56,'上一张','review_previous')
    button(review,171,415,137,56,'传照片','camera_share',True)
    button(review,326,415,138,56,'下一张','review_next')
    failure=label(review,16,350,448,28,'删除失败 请重试',18,'delete_failure',color=ORANGE,text_align='center')
    objects[failure].update(bind_target='visible',hidden=True)
    prompt=group(review,'delete_prompt',True)
    objects[prompt]['bg_color']=BG
    label(prompt,24,110,432,52,'删除这张照片？',28,text_align='center')
    label(prompt,24,180,432,36,'IMG_00000001.jpg',22,'delete_filename',text_align='center',font_charset='IMG_0123456789-.jpg')
    label(prompt,24,230,432,32,'删除后无法恢复',20,color=MUTED,text_align='center')
    button(prompt,24,320,208,64,'取消','delete_cancel')
    confirm=button(prompt,248,320,208,64,'删除','delete_confirm',True)
    objects[confirm]['bg_color']=ORANGE
    share=group(video,'photo_share_panel',True)
    # Leave the existing native QR canvas window unobscured (y=104..347).
    box(share,0,0,480,104);box(share,0,348,480,132)
    button(share,12,14,56,56,'‹','camera_share')
    label(share,88,24,360,44,'传照片',26)
    label(share,8,76,464,28,'连接下方热点 再扫码',18,'share_status',text_align='center',font_charset='连接下方热点 再扫码正在请稍候手机切回同一 Wi-Fi下载失败可继续用')
    label(share,16,350,448,26,'Mosaico-Photo-0000',18,'share_ssid',color=TEXT,font_charset='abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_. ')
    label(share,16,377,130,26,'连接密码',18,color=MUTED)
    label(share,146,377,318,26,'000000000000',18,'share_password',color=MUTED,font_charset='abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_. ')
    label(share,16,403,448,24,'192.168.4.1:8080',16,'share_address',color=MUTED,font_charset='0123456789.:abcdefghijklmnopqrstuvwxyz- ')
    button(share,146,434,188,40,'返回拍照','camera_share')
    return dict(screen='camera',w=480,h=480,screen_bg=BG,font='fonts/NotoSansSC-Regular.ttf',default_font_size=20,swipe=False,objects=objects)

def shell_scene(scene):
    objects=scene['objects'];scene['screen_bg']=BG
    for o in objects:
        if 'fg_color' in o and o['fg_color'] not in (TEXT,MUTED,ORANGE):o['fg_color']=TEXT
        if 'border_color' in o:o['border_color']=MUTED
        if o.get('bg_color') in ('#FAFAF7','#FFFFFF'):o['bg_color']=BG
        elif 'bg_color' in o and o['bg_color'] not in (BG,CARD,RAISED,TEXT,ORANGE):o['bg_color']=RAISED if o['type']=='button' else CARD
        if o['type']=='button':o['radius']=min(20,o['h']//2)
        if o['type']=='keyboard':
            o.update(key_color=RAISED,function_color=RAISED,function_text_color=TEXT,
                     delete_color=RAISED,delete_text_color=TEXT,space_color=RAISED,
                     space_text_color=TEXT,ok_color=ORANGE,ok_text_color=BG)
        if o.get('parent')==-1 and o['w']==480:o['bg_color']=BG
    def find(name):return next(i for i,o in enumerate(objects) if o.get('name')==name)
    source={}
    for i in (1,2,5,47,48,49,50,51,52,53,54,55):
        name=f'vibe_source_{i}'
        source[i]=next((n for n,o in enumerate(objects) if o.get('name')==name),i)
        objects[source[i]]['name']=name
    def children(index):return [o for o in objects if o.get('parent')==index]
    def add(kind,parent,x,y,w,h,**kw):
        objects.append(dict(type=kind,parent=parent,x=x,y=y,w=w,h=h,**kw));return len(objects)-1
    def asset(parent,name,x,y,size=32):
        if not any(o.get('parent')==parent and o.get('image')=='assets/'+name+'.png' for o in objects):
            add('image',parent,x,y,size,size,image='assets/'+name+'.png')
    def recolor(index):
        for o in children(index):
            if o['type']=='label':o['fg_color']=BG
    # Six real slots: retain bindings and align visual and hold/tap geometry.
    for i in range(6):
        tile=find('mirror_installed' if i==0 else f'app_tile{i}')
        label=find('mirror_name' if i==0 else f'app_label{i}')
        x=26+i%3*160;y=124+i//3*150
        objects[tile].update(x=x,y=y,w=108,h=108)
        objects[label].update(x=x-14,y=y+110,w=136)
        for child in children(tile):
            if child['type']=='button':child.update(w=108,h=108,radius=28,bg_color=RAISED)
            elif child.get('name','').startswith('icon'):child.update(x=10,y=10)
        # Existing outlined camera/mirror/generic symbols remain independent.
        for kind in ('camera','mirror','generic'):
            icon=find(f'icon{i}_{kind}')
            for shape in children(icon):
                shape['bg_color']=RAISED if shape.get('border_width') else TEXT
                if shape.get('border_width'):shape['border_color']=TEXT
                if kind=='camera' and shape.get('y')==21:shape['border_color']=ORANGE
    objects[source[1]].update(text='Mosaico',font_size=16,fg_color=MUTED)
    objects[source[2]].update(y=55,font_size=34)
    objects[source[5]]['hidden']=True
    objects[find('app_count')].update(fg_color=MUTED,font_size=18)
    hotspot=find('toggle_hotspot')
    objects[hotspot].update(x=348,y=420,w=108,h=44)
    for child in children(hotspot):child.update(text='热点',w=108,h=44,font_size=20)
    settings_button=next(i for i,o in enumerate(objects) if o.get('callback')=='open_settings')
    objects[settings_button].update(x=416,y=12,w=48,h=48,radius=24)
    for child in children(settings_button):
        if child['type']=='label':child['hidden']=True
    asset(settings_button,'settings-32-white',8,8)
    # Consistent round back target and left aligned page headings.
    back_buttons=[]
    for i,o in enumerate(objects):
        if o.get('callback') in ('settings_back','return_home') and o['y']<30 and o['w']<150:
            o.update(x=16,y=20,w=56,h=56,radius=28,bg_color=RAISED)
            for child in children(i):
                if child['type']=='label':child['hidden']=True
            back_buttons.append(i)
        if o.get('text') and o.get('parent',-1)>=0 and objects[o['parent']].get('parent')==-1 and o.get('y',999)<30 and o.get('x',0)>=140:
            o.update(x=88,y=27,w=368,h=44,font_size=26,text_align='left')
    for i in back_buttons:
        if not any(o.get('parent')==i and o['type']=='image' for o in objects):
            objects.append(dict(type='image',parent=i,x=12,y=12,w=32,h=32,image='assets/back-32-white.png'))
    for name in ('mirror','install','manage','settings'):
        parent=find(name)
        for o in children(parent):
            if o['type']=='label' and o.get('text')=='映屏':o.update(text='投屏')
    for action,y,title,glyph in (('open_wifi',100,'Wi-Fi','wifi-32-cream'),('open_bluetooth',196,'蓝牙','settings-32-white')):
        i=next(i for i,o in enumerate(objects) if o.get('callback')==action)
        objects[i].update(x=16,y=y,w=448,h=80,bg_color=CARD)
        for child in children(i):
            if child['type']=='label':child.update(x=84,w=310,h=80,text=title,font_size=24,text_align='left')
        if action=='open_bluetooth':
            for old in children(i):
                if old.get('image')=='assets/settings-32-white.png':old['hidden']=True
            if not any(o.get('parent')==i and o.get('image')=='assets/bluetooth.svg' for o in objects):
                add('image',i,22,24,32,32,image='assets/bluetooth.svg')
        else:asset(i,glyph,22,24)
        asset(i,'chevron-20-dim',408,30,20)
    if not any(o.get('name')=='vibe_manage_apps' for o in objects):
        i=add('button',find('settings'),16,292,448,80,bg_color=CARD,radius=20,callback='settings_back',name='vibe_manage_apps')
        asset(i,'grid-32-white',22,24);asset(i,'chevron-20-dim',408,30,20)
        add('label',i,84,8,310,34,text='管理应用',font_size=24,fg_color=TEXT)
        add('label',i,84,43,310,30,text='返回桌面，长按应用图标',font_size=18,fg_color=MUTED)
    # Real connection guide, grouped into the same cards as the official UI.
    if not any(o.get('name')=='vibe_mirror_hero' for o in objects):
        parent=find('mirror')
        hero=add('container',parent,16,100,448,140,bg_color=CARD,radius=20,name='vibe_mirror_hero',_paint_order=47)
        for i,geometry in {48:(24,84,400,44),49:(176,22,94,62),50:(246,54,28,46)}.items():
            objects[source[i]].update(parent=hero,x=geometry[0],y=geometry[1],w=geometry[2],h=geometry[3])
        objects[source[48]].update(text='等待你的 iPhone',font_size=26)
        objects[source[47]]['hidden']=True
        for indices,y,h in (((51,52,53),252,90),((54,55),354,76)):
            row=add('container',parent,16,y,448,h,bg_color=CARD,radius=20,_paint_order=indices[0]-1)
            for offset,i in enumerate(indices):objects[source[i]].update(parent=row,x=24 if offset==0 else 58,y=6+offset*25,w=390,h=28,font_size=22 if offset==0 else 18,fg_color=TEXT if offset==0 else MUTED)
    objects[find('vibe_mirror_hero')]['_paint_order']=source[48]-.5
    objects[objects[source[51]]['parent']]['_paint_order']=source[51]-.5
    objects[objects[source[54]]['parent']]['_paint_order']=source[54]-.5
    # Primary completion and destructive actions are visually distinct.
    for i,o in enumerate(objects):
        if o.get('callback')=='delete_confirm':o['bg_color']=ORANGE;recolor(i)
    error=find('error');objects[error]['bg_color']=RAISED
    # Compress only the static placeholder; live canvas frames remain RGB565.
    objects[find('video_visible')]['bg_color']='#000000'
    objects[find('video_canvas')]['codec']='auto'
    ordered=sorted(enumerate(objects),key=lambda pair:pair[1].get('_paint_order',pair[0]))
    remap={old:new for new,(old,_) in enumerate(ordered)}
    for _,obj in ordered:
        obj['parent']=remap[obj['parent']] if obj['parent']>=0 else -1
        obj.pop('_paint_order',None)
    scene['objects']=[obj for _,obj in ordered]
    return scene

def main():
    shell=ROOT/'projects/mosaico_shell/components/app_shell/ui/main.json'
    camera=ROOT/'projects/light_camera/components/app_camera/ui/main.json'
    source=ROOT/'submodule/esp-mosaico-utils/esp-mosaico-vibe-mode/firmware/vibe-mode/ui/assets/icons'
    for path in (shell,camera):
        (path.parent/'assets').mkdir(exist_ok=True)
        for name in ('back-32-white','settings-32-white','wifi-32-cream','chevron-20-dim','grid-32-white'):
            shutil.copyfile(source/(name+'.png'),path.parent/'assets'/(name+'.png'))
    shell.write_text(json.dumps(shell_scene(json.loads(shell.read_text())),ensure_ascii=False,indent=2)+'\n')
    camera.write_text(json.dumps(camera_scene(),ensure_ascii=False,indent=2)+'\n')

if __name__=='__main__':main()
