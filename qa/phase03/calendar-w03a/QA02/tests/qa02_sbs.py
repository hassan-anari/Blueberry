from PIL import Image, ImageDraw, ImageFont
import os
D='q2src/docs/design/layouts/'; A='qa_cal2/art/16452536506/ui-window-w03a/W03A-PLAN-02_populated_'
O='qa_cal2/sbs/'
try: F=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',22)
except: F=ImageFont.load_default()
def lab(im,t):
    h=40; c=Image.new('RGB',(im.width,im.height+h),(255,255,255)); c.paste(im,(0,h))
    ImageDraw.Draw(c).text((10,8),t,fill=(180,0,0),font=F); return c
def sbs(a,ta,b,tb,out,scale=1.0):
    if scale!=1.0:
        a=a.resize((int(a.width*scale),int(a.height*scale)),Image.LANCZOS); b=b.resize((int(b.width*scale),int(b.height*scale)),Image.LANCZOS)
    a=lab(a,ta); b=lab(b,tb); g=12
    c=Image.new('RGB',(a.width+b.width+g,max(a.height,b.height)),(255,0,0)); c.paste(a,(0,0)); c.paste(b,(a.width+g,0)); c.save(O+out); print(out,c.size)
looks=[('en-dark',D+'PLAN-02-Calendar.png'),('en-light',D+'variants/en-light/PLAN-02-Calendar.png'),('fa-dark',D+'variants/fa-dark/PLAN-02-Calendar.png'),('fa-light',D+'variants/fa-light/PLAN-02-Calendar.png')]
for lk,r in looks:
    R=Image.open(r).convert('RGB'); X=Image.open(A+lk+'_1600x1000.png').convert('RGB')
    sbs(R,f'REFERENCE {lk} (PLAN-02 approved)',X,f'ACTUAL {lk} Win32 @4c7b225',f'01_full_{lk}.png',0.6)
R=Image.open(D+'PLAN-02-Calendar.png').convert('RGB'); X=Image.open(A+'en-dark_1600x1000.png').convert('RGB')
sbs(R.crop((260,0,1600,170)),'REF header/toolbar (en-dark)',X.crop((260,0,1600,170)),'ACTUAL header/toolbar (en-dark)','02_toolbar_en-dark.png')
sbs(R.crop((270,120,980,500)),'REF grid detail: ruled 7-col grid, 1px lines, no gaps',X.crop((270,165,980,545)),'ACTUAL grid detail: separate rounded tiles, ~7px gaps','03_grid_en-dark.png')
sbs(R.crop((550,320,1000,420)),'REF chips (2x)',X.crop((540,335,990,435)),'ACTUAL chips (2x)','04_chips_en-dark.png',2.0)
sbs(R.crop((1250,120,1600,780)),'REF right column 320px',X.crop((1236,170,1600,870)),'ACTUAL right column 330px','05_side_en-dark.png')
for lk in ['en-dark','fa-dark']:
    r=dict(looks)[lk]; R=Image.open(r).convert('RGB').resize((1280,800),Image.LANCZOS); X=Image.open(A+lk+'_1280x720.png').convert('RGB')
    sbs(R,f'REF {lk} scaled to 1280 (no PLAN-02 min-size ref; spec: cells >=120x96 else switch view)',X,f'ACTUAL {lk} 1280x720: cells ~90x83, chips "Fil..."','06_min_'+lk+'.png',0.75)
Rf=Image.open(D+'variants/fa-dark/PLAN-02-Calendar.png').convert('RGB'); Xf=Image.open(A+'fa-dark_1600x1000.png').convert('RGB')
sbs(Rf.crop((0,0,700,170)),'REF FA-dark toolbar (start=right)',Xf.crop((0,0,700,170)),'ACTUAL FA-dark toolbar','07_rtl_toolbar_fa-dark.png')
sbs(Rf.crop((360,120,1330,500)),'REF FA-dark grid',Xf.crop((365,165,1335,545)),'ACTUAL FA-dark grid','08_rtl_grid_fa-dark.png')
