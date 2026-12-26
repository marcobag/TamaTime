'use strict';

// Build the four native Originale backplates from the very same monochrome
// scanlines used by the watch for active indicators. No drawing library or
// network dependency. Run with Node 22+ after changing the mask geometry.
const fs = require('node:fs');
const path = require('node:path');
const zlib = require('node:zlib');
const project = path.resolve(__dirname, '../TamaTime');
const source = fs.readFileSync(path.join(project,'src/c/lcd_symbols.h'),'utf8');
const rows = source.match(/0x[0-9a-f]+/g).map(Number);
if (rows.length !== 8*28) throw Error('Expected eight LCD symbols');
const palette = [
  '000000','ffffff','ffff00','ffaa00','ff5500','ff55aa','aa55aa','00aaff',
  '55ffff','ffffaa','555555','aaaaaa','aaffff','ffaaff','000055','aa5500'
];
function u32(n) { const b=Buffer.alloc(4); b.writeUInt32BE(n); return b; }
function chunk(name,payload) {
  const block=Buffer.concat([Buffer.from(name),payload]);
  return Buffer.concat([u32(payload.length),block,u32(zlib.crc32(block))]);
}
function png(w,h,pixel) {
  const raw=Buffer.alloc((1+w/2)*h);
  for(let y=0;y<h;y++) for(let x=0;x<w;x+=2) {
    raw[(1+w/2)*y+1+x/2]=pixel(x,y)*16+pixel(x+1,y);
  }
  return Buffer.concat([Buffer.from('89504e470d0a1a0a','hex'),
    chunk('IHDR',Buffer.concat([u32(w),u32(h),Buffer.from([4,3,0,0,0])])),
    chunk('PLTE',Buffer.from(palette.join(''),'hex')),
    chunk('IDAT',zlib.deflateSync(raw,{level:9})),chunk('IEND',Buffer.alloc(0))]);
}
function plate(round,large) {
  const w=round?260:200, h=round?260:228, cx=w/2, cy=round?148:129;
  const scale=large?4:3, pitch=large?33:27, dx=pitch*2+2, dy=scale*8+30;
  function pixel(px,py) {
    const x=px-cx, y=py-cy, ax=Math.abs(x), ay=Math.abs(y);
    // Flat LCD, inner bevel and the two rows of translucent printed symbols.
    const rx=Math.max(0,ax-dx+8),ry=Math.max(0,ay-dy+8),r=rx*rx+ry*ry;
    if(r<=64){
      if(ay<=8*scale+1) {
        const yy=py-(cy-8*scale), xx=px-(cx-16*scale);
        const tile=Math.floor((xx+16)/32)+Math.floor((yy+9)/18);
        const a=Math.abs((xx+48)%32-16),b=Math.abs((yy+27)%18-9);
        if(a*9+b*16<=140) return tile%2 ? 12:13;
        return 1;
      }
      const col=Math.floor((x+2*pitch+0.5)/pitch);
      if(col>=0&&col<4) {
        const u=x-Math.floor((2*col-3)*pitch/2)+14, v=y-Math.sign(y)*(8*scale+16)+14;
        const id=col+(y>0?4:0);
        if(u>=0&&u<28&&v>=0&&v<28&&(rows[28*id+v]&(1<<u))) return 10;
      }
      return 9;
    }
    if(r<=100) return 10;
    if(r<=144) return y<0?11:1;
    const top=round?34:22;
    const t=(py-top)/(h-top-2);
    if(t<=0||t>=1) return 0;
    const half=(round?98:90)*Math.sqrt(4*t*(1-t))*(0.78+0.397*t);
    const edge=half-ax;
    if(edge<0) return 0;
    // A broad lower body and three amber keys, with the centre key lower.
    for(const k of [-1,0,1]) {
      const u=x-k*(round?43:37),v=py-h+(k?(round?32:22):(round?20:14));
      const d=u*u+v*v;
      if(d<=(round?11:9)**2) {
        if(d>(round?9:7)**2) return v<0?15:1;
        if((u+3)**2+(v+4)**2<6)return 1;
        return v>(round?6:4)?3:2;
      }
    }
    // A printed zigzag band just beyond the display's rim.
    const wave=1-Math.abs(((x+180)%30)/15-1);
    if(ay<dy+6+wave*8 && ax<dx+5+Math.abs(((py+1)%25)-12)*.6) return 1;
    const a=x/(round?98:90), b=t+.17*a-.06*Math.sin(a*6+t*3);
    let color;
    if(t<.34) color=x<0?3:2;
    else if(b<.53) color=4;
    else if(b<.75) color=5;
    else if(a<.08) color=6;
    else color=7;
    if(t<.37&&x<0&&a<-.55+t*.16) color=4;
    if(t>.45&&a>.06)color=t>.8&&a<.32?7:8;
    if(t>.69&&a<0&&t>.78-.09*a)color=6;
    if(t>.80&&a>.20)color=7;
    if(t<.25&&ax<58)color=2;
    if(edge<1.6) return color===2||color===3?3:color===8?7:color===5?6:color;
    if((t<.12&&edge<5)||(a<-.62&&t<.46&&edge>4&&edge<8)||
       (a<-.72&&t>.49&&t<.62&&edge>4&&edge<8))return 1;
    if((t>.68&&Math.abs(t-(.78-.09*a))<.009&&a<0)||
       (a>.06&&Math.abs(a-.21+(.89-t)*.62)<.028&&t>.74)) return 1;
    return color;
  }
  return png(w,h,pixel);
}
const plates=[];
for(const model of ['Emery','Gabbro']) for(const size of ['Normal','Large']){
  const data=plate(model==='Gabbro',size==='Large');
  fs.writeFileSync(path.join(project,'resources/images/egg'+model+size+'.png'),data);
  plates.push(data.toString('base64'));
}
const config=path.join(project,'config.html');
const html=fs.readFileSync(config,'utf8');
if (html.includes('const eggPlates = ')) {
  fs.writeFileSync(config,html.replace(/^const eggPlates = .*;$/m,()=> 'const eggPlates = '+JSON.stringify(plates)+';'));
}
