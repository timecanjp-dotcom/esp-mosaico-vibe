"""Drive native GSP pointer input through its documented control API.
Official mosaico.py builds/starts/stops the backend and simulator. No device I/O.
"""
from pathlib import Path
import errno, json, os, socket, subprocess, sys, tempfile, time
sys.dont_write_bytecode=True
ROOT=Path(__file__).resolve().parents[3]
TOOLS=Path(__file__).resolve().parent
PROJECT=ROOT/'projects/mosaico_shell'
SIM_DURATION_SECONDS=60  # Catalog clicks and long presses exceed the smoke preview's 10 seconds.
sys.path.insert(0,str(PROJECT/'managed_components/espressif__esp-gsp/tools/sim_bridge'))
from rpc_client import Peer

def check_case(case, output):
    folder=output/case;folder.mkdir()
    project=ROOT/'projects/light_camera' if case in ('camera','camera-files') else PROJECT
    backend='camera_backend_assets' if case in ('camera','camera-files') else 'shell_backend_assets'
    state_file=folder/'state.json'
    with tempfile.TemporaryDirectory(prefix='mosaico-ui-',dir='/tmp') as short:
        api_socket=Path(short)/'control.sock'
        transport=os.environ.get('MOSAICO_SIM_API_TRANSPORT','unix')
        if transport=='tcp':
            # Documented loopback API transport; no device/Gateway access.
            with socket.socket(socket.AF_INET,socket.SOCK_STREAM) as reservation:
                reservation.bind(('127.0.0.1',0));api_address=reservation.getsockname()
            api_url=f'tcp://{api_address[0]}:{api_address[1]}'
        elif transport=='unix':
            api_address=str(api_socket);api_url='unix://'+str(api_socket)
        else:raise ValueError('Unsupported simulator API transport')
        env=dict(os.environ,MOSAICO_REAL_SIM=os.environ['GSP_SIM_EXECUTABLE'],
                 GSP_SIM_EXECUTABLE=str(TOOLS/'sim_host_with_api.py'),
                 MOSAICO_SIM_API=api_url,
                 MOSAICO_SIM_API_JSON=str(project/'build-sim'/backend/'bundle_gsp.api.json'),
                 MOSAICO_SIM_STATE_FILE=str(state_file),MOSAICO_SIM_CASE=case,
                 CAMERA_SIM_STATE=str(state_file),CAMERA_SIM_OUTPUT=str(folder/'photos'))
        with (folder/'run.log').open('w') as log:
            process=subprocess.Popen([sys.executable,str(ROOT/'mosaico.py'),'project','sim',
                '--project',str(project),'--headless','--duration',str(SIM_DURATION_SECONDS)],cwd=ROOT,
                env=env,stdout=log,stderr=subprocess.STDOUT,start_new_session=True)
            sock=socket.socket(socket.AF_INET if transport=='tcp' else socket.AF_UNIX,socket.SOCK_STREAM)
            reader=writer=None
            try:
                deadline=time.monotonic()+90
                while True:
                    if process.poll() is not None:raise RuntimeError(f'{case}: preview stopped; see {folder}/run.log')
                    try:sock.connect(api_address);break
                    except OSError as error:
                        if error.errno==errno.EISCONN:break
                        if error.errno not in (errno.ENOENT,errno.ECONNREFUSED):raise
                        if time.monotonic()>=deadline:raise TimeoutError('Simulator control socket not ready')
                        sock.close()
                        sock=socket.socket(socket.AF_INET if transport=='tcp' else socket.AF_UNIX,socket.SOCK_STREAM)
                        time.sleep(.1)
                reader=sock.makefile('rb');writer=sock.makefile('wb');peer=Peer(reader,writer)
                def call(method,params=None):
                    reply=peer.call(method,params)
                    if 'error' in reply:raise RuntimeError(reply)
                    return reply.get('result')
                def state(page,error=0,**expected):
                    end=time.monotonic()+10
                    while True:
                        try:value=json.loads(state_file.read_text())
                        except (FileNotFoundError,json.JSONDecodeError):value={}
                        if value.get('page')==page and value.get('error')==error and all(value.get(k)==v for k,v in expected.items()):
                            call('wait',{'frames':8});return value
                        if process.poll() is not None:raise RuntimeError('Preview stopped while waiting for state')
                        if time.monotonic()>=end:
                            raise AssertionError(f'{case}: expected page={page} error={error}, got {value}')
                        call('wait',{'frames':2})
                        time.sleep(.05)
                def capture(name):
                    call('screenshot',{'path':str(folder/(name+'.png')),'format':'png'})
                    if not (folder/(name+'.png')).is_file():raise AssertionError('Screenshot not saved')
                    if name in ('start-error','stop-error') or (case=='video' and name=='waiting'):
                        # Check a real rendered error surface, not merely the
                        # business error flag. PPM needs no extra image package.
                        ppm=folder/(name+'.ppm')
                        call('screenshot',{'path':str(ppm),'format':'ppm'})
                        magic,dimensions,maximum,pixels=ppm.read_bytes().split(b'\n',3)
                        assert magic==b'P6' and dimensions==b'480 480' and maximum==b'255'
                        def pixel(x,y):return pixels[(y*480+x)*3:(y*480+x+1)*3]
                        if case=='video' and name=='waiting':
                            center=pixel(240,240)
                            assert center[1]>180 and center[0]<50 and center[2]<50, 'Canvas frame is not visible'
                            return
                        background=pixel(10,10)
                        assert all(sum(pixel(x,y))>sum(background)+15 for x,y in [(40,400),(435,420)]), 'Error surface is absent in rendered frame'
                def tap(x,y):call('tap',{'x':x,'y':y})
                def swipe_bottom():
                    call('feed_pointer',{'x':240,'y':470,'pressed':True});call('wait',{'frames':2})
                    call('feed_pointer',{'x':240,'y':410,'pressed':True});call('wait',{'frames':2})
                    call('feed_pointer',{'x':240,'y':350,'pressed':False})
                initial=state(2 if case in ('camera','camera-files') else 0);capture('initial')
                if case=='hotspot':
                    tap(400,440);state(15,hotspot_active=False);capture('default-off')
                    tap(370,440);state(15,hotspot_active=True);capture('shared-hotspot')
                    tap(370,440);state(15,hotspot_active=False);capture('hotspot-off')
                    tap(370,440);state(15,hotspot_active=True);capture('hotspot-reenabled')
                    tap(105,440);state(0,hotspot_active=True)
                    tap(400,440);state(15,hotspot_active=True)
                    tap(370,440);state(15,hotspot_active=False)
                    tap(105,440);state(0,hotspot_active=False)
                    tap(400,440);state(15,hotspot_active=False);capture('still-off')
                    tap(105,440);state(0,hotspot_active=False)
                elif case=='mirror-hotspot':
                    assert not initial['hotspot_active']
                    tap(80,175);state(2,hotspot_active=True);capture('mirror-waiting')
                    tap(40,40);state(0,hotspot_active=False)
                    tap(400,440);state(15,hotspot_active=False);capture('hotspot-settings')
                    tap(370,440);state(15,hotspot_active=True)
                    tap(105,440);state(0,hotspot_active=True)
                    tap(80,175);state(2,hotspot_active=True)
                    tap(40,40);state(0,hotspot_active=False)
                elif case=='battery-charging':
                    capture('charging')
                    ppm=folder/'charging.ppm'
                    call('screenshot',{'path':str(ppm),'format':'ppm'})
                    pixels=ppm.read_bytes().split(b'\n',3)[3]
                    assert any(g>140 and g>r+60 and g>b+30
                               for y in range(8,22) for x in range(311,323)
                               for r,g,b in [pixels[(y*480+x)*3:(y*480+x)*3+3]])
                    for y in range(30):
                        row=pixels[y*480*3:(y+1)*480*3]
                        background=row[:3]
                        assert row[:140*3]==row[340*3:]==background*140
                elif case=='status-bar':
                    capture('desktop-status')
                    tap(440,59);state(8);capture('settings-status')
                    tap(240,427);call('wait',{'frames':10});state(8)
                    tap(230,144);state(9);capture('wifi-status')
                    tap(40,54);state(8);tap(40,54);state(0)
                    tap(400,440);state(15,hotspot_active=False)
                    tap(370,440);state(15,hotspot_active=True);capture('hotspot-on-status')
                    tap(370,440);state(15,hotspot_active=False);capture('hotspot-off-status')
                elif case=='camera-files':
                    state(2,camera_filter=0)
                    tap(80,435);state(2,reviewing=True);capture('file-empty')
                    tap(40,40);state(2,reviewing=False)
                    tap(240,435);state(2,saved_count=1)
                    tap(400,435);state(2,camera_filter=2)
                    tap(400,435);state(2,camera_filter=5)
                    tap(240,435);state(2,saved_count=2)
                    tap(80,435);state(2,reviewing=True)
                    def photo_capture(name,gray):
                        call('wait',{'frames':30});capture(name)
                        ppm=folder/(name+'.ppm');call('screenshot',{'path':str(ppm),'format':'ppm'})
                        pixels=ppm.read_bytes().split(b'\n',3)[3]
                        rgb=pixels[(224*480+240)*3:(224*480+240)*3+3]
                        assert (max(rgb)-min(rgb)<12)==gray, f'Unexpected saved JPEG colors: {list(rgb)}'
                    photo_capture('file-latest',True)
                    tap(80,445);photo_capture('file-older',False)
                    tap(400,445);photo_capture('file-next',True)
                    tap(40,40);state(2,reviewing=False,saved_count=2)
                    tap(40,40);state(0)
                    photos=sorted(p.name for p in (folder/'photos/light_camera/data').rglob('*.jpg'))
                    assert photos==['2026-11-20-12-14-08-02.jpg','2026-11-20-12-14-08.jpg']
                elif case=='camera':
                    state(2,camera_filter=0,front=False)
                    tap(405,40);state(2,front=True);capture('front-mode')
                    tap(290,40);state(2,flash_enabled=1);capture('flash-on')
                    tap(290,40);state(2,flash_enabled=0);capture('flash-off')
                    tap(80,435);state(2,reviewing=True,photo_count=0);capture('review-empty')
                    tap(40,40);state(2,reviewing=False)
                    tap(400,435);state(2,camera_filter=2);capture('fuji-cc')
                    tap(400,435);state(2,camera_filter=5)
                    capture('leica-mono')
                    tap(240,435);state(2,saved_count=1);capture('saved')
                    tap(400,435);state(2,camera_filter=0)
                    tap(240,435);state(2,saved_count=2)
                    tap(80,435);state(2,reviewing=True,review_index=2,photo_count=2);capture('review-latest')
                    tap(80,445);state(2,review_index=1);capture('review-older')
                    tap(400,445);state(2,review_index=2)
                    tap(400,445);state(2,review_index=2)
                    tap(240,445);state(2,sharing=True,reviewing=False,ui_screen=3);capture('photo-share')
                    tap(240,450);state(2,sharing=False)
                    tap(80,435);state(2,reviewing=True)
                    tap(40,40);state(2,reviewing=False,camera_filter=0,saved_count=2,front=True)
                    tap(40,40);state(0)
                elif case=='grid':
                    assert initial['app_count']==6
                    for i, app in enumerate(('light_camera','mirror','online_radio','voice_recorder','app_4','app_5')):
                        tap(80+i%3*160,178+i//3*150)
                        state(2,app_name=app)
                        tap(40,40);state(0)
                elif case=='headphones':
                    tap(440,59);state(8)
                    tap(240,236);state(11,bt_count=1);capture('numeric-comparison')
                    tap(240,183);state(11,bt_count=2);capture('bluetooth')
                    tap(240,452);state(16,headphone_state=0);capture('pairing-instructions')
                    tap(240,190);state(16,headphone_state=1);capture('scanning')
                    state(16,headphone_state=0,headphone_count=4);capture('discovered')
                    tap(240,432);state(16,headphone_offset=3)
                    tap(240,260);state(16,headphone_state=2)
                    state(16,headphone_state=0,headphone_error=-1);capture('pairing-failed')
                    tap(240,432);state(16,headphone_offset=0)
                    tap(240,260);state(16,headphone_state=2)
                    state(16,headphone_state=3,headphone_error=0);capture('connected')
                    tap(240,190);state(16,headphone_state=0)
                    tap(40,44);state(11);tap(40,44);state(8)
                elif case=='pagination':
                    def pointer(x,y,pressed=True,frames=4):
                        call('feed_pointer',{'x':x,'y':y,'pressed':pressed})
                        call('wait',{'frames':frames})
                    def swipe(x1,y1,x2,y2):
                        pointer(x1,y1)
                        for i in range(1,5):
                            pointer(x1+(x2-x1)*i//4,y1+(y2-y1)*i//4)
                        pointer(x2,y2,False,12)
                    assert initial['app_count']==8 and initial['app_offset']==0
                    swipe(80,180,80,340)
                    state(0,app_offset=0)
                    # A distant release and one stray held sample must not move the page.
                    pointer(375,179)
                    pointer(80,179,False,24)
                    state(0,app_offset=0)
                    pointer(375,179)
                    pointer(140,179)
                    pointer(140,179,False,24)
                    state(0,app_offset=0)
                    pointer(412,182)
                    pointer(381,182)
                    pointer(367,182)
                    pointer(88,182)
                    pointer(88,182,False,22)
                    state(0,app_offset=0)
                    capture('after-noise')
                    assert (folder/'initial.png').read_bytes()==(folder/'after-noise.png').read_bytes()
                    # A real drag can resume after the renderer misses several touch samples.
                    pointer(400,179)
                    pointer(380,179)
                    pointer(350,179)
                    pointer(80,179)
                    pointer(64,179)
                    pointer(64,179,False,24)
                    state(0,app_offset=6,app_name='hourglass')
                    swipe(80,175,390,175)
                    state(0,app_offset=0,app_name='light_camera')
                    pointer(375,179)
                    pointer(354,179)
                    pointer(339,179,frames=18)
                    capture('short-drag')
                    pointer(80,179,False,25)
                    state(0,app_offset=0)
                    capture('rebounded')
                    assert (folder/'initial.png').read_bytes()!=(folder/'short-drag.png').read_bytes()
                    assert (folder/'initial.png').read_bytes()==(folder/'rebounded.png').read_bytes()
                    pointer(375,179)
                    pointer(330,179)
                    pointer(277,179)
                    pointer(231,179)
                    pointer(185,179,frames=12)
                    state(0,app_offset=0)
                    capture('held-between-pages')
                    intermediate=folder/'held-between-pages.ppm'
                    call('screenshot',{'path':str(intermediate),'format':'ppm'})
                    pixels=intermediate.read_bytes().split(b'\n',3)[3]
                    dot=(148*480+330)*3
                    assert sum(pixels[dot:dot+3])>60,'Second page should already be visible under the finger'
                    pointer(375,179,False)
                    state(0,app_offset=6,app_name='hourglass');capture('page-two')
                    pointer(80,175)
                    pointer(80,175,False)
                    state(2,app_name='hourglass')
                    tap(40,40)
                    state(0,app_offset=6,app_name='hourglass')
                    swipe(375,180,115,180)
                    state(0,app_offset=6)
                    swipe(80,175,390,175)
                    state(0,app_offset=0,app_name='light_camera');capture('page-one')
                    # Replay the reported 84 px deliberate drag with release after the flick window.
                    pointer(352,190)
                    pointer(326,190)
                    pointer(297,190)
                    pointer(268,190,frames=18)
                    pointer(268,190,False)
                    state(0,app_offset=6,app_name='hourglass')
                    swipe(80,175,390,175)
                    state(0,app_offset=0,app_name='light_camera')
                    swipe(80,175,390,175)
                    state(0,app_offset=0)
                    pointer(80,175)
                    pointer(80,175,False)
                    state(2,app_name='light_camera')
                elif case=='pagination-many':
                    def swipe(start, end):
                        for i in range(5):
                            call('feed_pointer',{'x':start+(end-start)*i//4,'y':178,'pressed':True})
                            call('wait',{'frames':4})
                        call('feed_pointer',{'x':end,'y':178,'pressed':False})
                        call('wait',{'frames':25})
                    assert initial['app_count']==20
                    for offset in (6,12,18):
                        swipe(375,120)
                        state(0,app_offset=offset)
                    capture('last-page')
                    for offset in (12,6,0):
                        swipe(80,335)
                        state(0,app_offset=offset)
                elif case=='pagination-stalled':
                    # The queue accepts requests, but the worker never publishes a new offset.
                    def press(x, down):
                        call('feed_pointer',{'x':x,'y':177,'pressed':down})
                        call('wait',{'frames':4})
                    for x in (375,45,320,265,210,150):
                        press(x,True)
                    press(150,False)
                    call('wait',{'frames':100})
                    state(0,app_offset=0)
                    capture('page-two-without-prefetch')
                    press(80,True)
                    press(80,False)
                    state(2,app_name='hourglass',app_offset=0)
                    tap(40,40)
                    state(0,app_offset=0)
                    for x in (80,130,190,255,330):
                        press(x,True)
                    press(330,False)
                    call('wait',{'frames':36})
                    press(80,True)
                    press(80,False)
                    state(2,app_name='light_camera',app_offset=0)
                elif case=='catalog':
                    assert initial['app_count']==2
                    tap(440,59);state(8);capture('settings')
                    tap(240,140);state(9);capture('wifi')
                    tap(200,220);state(10);capture('wifi-password')
                    tap(40,40);state(9)
                    tap(40,40);state(8)
                    tap(240,236);state(11);capture('bluetooth')
                    tap(40,40);state(8);tap(40,40);state(0)
                    tap(224,180);state(2,app_name='mirror');capture('second-app')
                    tap(40,40);state(0)
                    tap(80,180);state(2,app_name='light_camera');tap(40,40);state(0)
                    call('feed_pointer',{'x':224,'y':180,'pressed':True});call('wait',{'frames':60})
                    call('feed_pointer',{'x':224,'y':180,'pressed':False});state(7,app_name='mirror')
                    tap(200,210);state(5);tap(110,350)
                    state(0,app_name='light_camera',app_count=1,installed=True);capture('sibling-retained')
                elif case=='management':
                    tap(400,440);state(15,hotspot_active=False)
                    tap(370,440);state(15,hotspot_active=True);capture('radio-hotspot')
                    tap(370,440);state(15,hotspot_active=False)
                    tap(105,440);state(0,hotspot_active=False)
                    def hold_icon():
                        call('feed_pointer',{'x':80,'y':180,'pressed':True})
                        call('wait',{'frames':60})
                        call('feed_pointer',{'x':80,'y':180,'pressed':False})
                        state(7)
                    hold_icon();capture('manage')
                    tap(200,210);assert not state(5)['erase_data'];capture('delete-confirm')
                    tap(330,350);assert state(0)['installed'], 'Cancel removed app'
                    hold_icon();tap(200,210);state(5)
                    tap(200,265);state(5,erase_data=True);capture('delete-data-on')
                    tap(200,265);state(5,erase_data=False);capture('delete-data-off')
                    tap(200,265);state(5,erase_data=True)
                    tap(330,350);assert state(0)['installed'], 'Cancel removed app'
                    hold_icon();tap(200,210);state(5,erase_data=False)
                    tap(110,350);assert not state(0)['installed'];capture('deleted')
                    tap(400,440);state(15,app_count=0,hotspot_active=False)
                    tap(370,440);state(15,app_count=0,hotspot_active=True)
                    tap(370,440);state(15,app_count=0,hotspot_active=False)
                    tap(105,440);state(0,app_count=0,hotspot_active=False)
                elif case=='empty':
                    assert not initial['installed'] and initial['app_count']==0
                    tap(80,180);call('wait',{'frames':30});state(0)
                else:
                    tap(80,180)
                    if case=='start-fail':state(0,1);capture('start-error')
                    else:
                        state(2);capture('waiting')
                        if case=='normal':
                            # Ordinary viewfinder motion cannot request exit.
                            call('drag',{'x1':240,'y1':300,'x2':240,'y2':180})
                            call('wait',{'frames':30})
                            assert json.loads(state_file.read_text())['page']==2
                        swipe_bottom()
                        if case=='stop-fail':state(3,2);capture('stop-error')
                        else:
                            state(0);capture('returned')
                            tap(80,180);state(2)
                            tap(40,40)
                            state(0)
                (folder/'input-result.json').write_text(json.dumps({'case':case,'input_passed':True},indent=2))
                # The official runner closes its own backend/simulator normally.
                code=process.wait(timeout=SIM_DURATION_SECONDS+10)
                if code:raise RuntimeError(f'Official preview exited {code}; see {folder}/run.log')
                print(f'{case}: input and state checks passed; screenshots saved',flush=True)
            finally:
                try:sock.shutdown(socket.SHUT_RDWR)
                except OSError:pass
                if reader is not None:reader.close()
                if writer is not None:writer.close()
                sock.close()
                if process.poll() is None:
                    os.killpg(process.pid,__import__('signal').SIGINT)
                    try:process.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        process.terminate();process.wait(timeout=10)

if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser();parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--case',choices=['normal','empty','start-fail','stop-fail','video','management','catalog','pagination','pagination-many','pagination-stalled','headphones','grid','hotspot','mirror-hotspot','status-bar','battery-charging','camera','camera-files'])
    args=parser.parse_args();args.output.mkdir(parents=True,exist_ok=True)
    cases=[args.case] if args.case else ['normal','empty','start-fail','stop-fail','video','management','catalog','pagination','pagination-many','pagination-stalled','headphones','status-bar','battery-charging','camera']
    for case in cases:check_case(case,args.output)
    (args.output/'result.json').write_text(json.dumps({'native_input_passed':True,
        'cases':cases,
        'visual_review_pending':True,'hardware_tested':False},indent=2))
    print(f'Native UI input checks complete; visual review remains: {args.output}',flush=True)
