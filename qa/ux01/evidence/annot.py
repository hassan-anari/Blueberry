from PIL import Image, ImageDraw, ImageFont
import sys, json
A='/workspace/work/uxart/'; O='/workspace/work/ux01/evidence/annotated/'
F=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',18) if True else None
F2=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',16)
spec=json.load(open('/workspace/work/annot.json'))
for name,s in spec.items():
    im=Image.open(A+s['img']).convert('RGB'); W,H=im.size
    panel=Image.new('RGB',(W+520,H),(250,250,248)); panel.paste(im,(0,0)); d=ImageDraw.Draw(panel)
    y=20; d.text((W+20,y),name+' — deviations',fill=(20,20,20),font=F); y+=34
    for i,(box,label,sev) in enumerate(s['marks'],1):
        col=(230,40,40) if sev in('BLOCKER','DESIGN-BLOCKER','UX-BLOCKER') else (240,140,0) if sev=='HIGH' else (30,110,220)
        d.rectangle(box,outline=col,width=4)
        d.rectangle([box[0],box[1],box[0]+30,box[1]+26],fill=col); d.text((box[0]+8,box[1]+3),str(i),fill='white',font=F)
        # wrap label
        words=f'{i}. [{sev}] {label}'.split(); line=''; 
        for w in words:
            if d.textlength(line+' '+w,font=F2)>480: d.text((W+20,y),line,fill=col if line.startswith(f'{i}.') else (40,40,40),font=F2); y+=21; line=w
            else: line=(line+' '+w).strip()
        d.text((W+20,y),line,fill=(40,40,40),font=F2); y+=30
    d.text((W+20,H-30),'source: '+s['img'].split('/')[-1][:60],fill=(110,110,110),font=F2)
    panel.save(O+name+'.jpg',quality=82)
print('done')
