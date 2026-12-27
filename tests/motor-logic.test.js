// Runs the C++ Core class itself, with its types stripped, against a simulated 25 kHz timer.
const fs=require('fs');let s=fs.readFileSync(process.argv[2] || require('path').join(__dirname, '..', 'powder_feeder.h'),'utf8');s=s.slice(s.indexOf('class Core'),s.indexOf('// CORE-END'));
s=s.replace(/ public:/,'').replace(/inline __attribute__\(\(always_inline\)\) /g,'').replace(/^  (?:volatile )?(?:uint32_t|int32_t|float|bool) (\w+) = /gm,'  $1 = ')
 .replace(/^  (?:void|bool) (\w+\()/gm,'  $1').replace(/([(,]\s*)(?:int32_t|float|bool) (\w+)/g,'$1$2').replace(/^( +)(?:uint32_t|int32_t|float|bool) (\w+) =/gm,'$1let $2 =')
 .replace(/(\d)f\b/g,'$1').replace(/\(uint32_t\) (\([^;]*\));/g,'Math.floor$1;').replace('this.x','this.x').replace(/this->/g,'this.').replace('this.phase + this.inc','(this.phase + this.inc) % 4294967296').replace(/};\s*$/,'}');
const Core=eval('('+s+')');let bad=0;const ok=(n,c,x)=>{if(!c)bad++;console.log(c?'pass':'FAIL',n,x??'')};
function sim(c,sec,ev={}){let pos=0,last=-9,minGap=1e9,peak=0,t=0,log={};for(let k=0;k<sec*100;k++){if(ev[k])ev[k](c);c.update(0.01);const dir=c.forward?1:-1;for(let i=0;i<250;i++){t++;if(c.tick()){if(!c.enabled)log.off=1;pos+=dir;minGap=Math.min(minGap,t-last);last=t;}}peak=Math.max(peak,c.speed);}return{pos,last:last/25000,minGap,peak,...log};}
const rpm=r=>r/60*8000;let c,r;
c=new Core();c.start(48000,rpm(20),false,0);r=sim(c,25);ok('scoop: 6 turns exact',r.pos===48000,r.pos);ok('takes about 18 s',Math.abs(r.last-18.3)<0.5,r.last);ok('stops, driver off',!c.busy()&&!c.enabled);ok('speed as set',Math.abs(r.peak-rpm(20))<1,r.peak);
c=new Core();c.start(8000,rpm(60),false,0);r=sim(c,5);ok('one turn at 60 rpm exact',r.pos===8000,r.pos);ok('room between steps',r.minGap>=2,r.minGap);
c=new Core();c.start(48000,rpm(30),false,-800);r=sim(c,20);ok('pull back 0.1 turn',r.pos===47200,r.pos);
c=new Core();c.start(48000,rpm(20),false,-800);r=sim(c,20,{500:c=>c.stop()});ok('stop halts at once, no pull back',r.last<=5.001&&!c.busy(),r.last);
c=new Core();c.start(1e6,rpm(20),true,0);r=sim(c,10,{300:c=>c.release()});ok('run stops soon after release',r.last>3&&r.last<3.6&&!c.busy(),r.last);
c=new Core();c.start(-1e6,rpm(20),true,0);r=sim(c,3,{100:c=>c.release()});ok('reverse goes backwards',r.pos<0,r.pos);
c=new Core();c.start(48000,rpm(20),false,0);r=sim(c,25,{100:c=>c.release()});ok('releasing another button leaves scoop alone',r.pos===48000,r.pos);
c=new Core();c.start(48000,rpm(20),false,0);r=sim(c,25,{100:c=>c.start(-5000,rpm(20),true,0)});ok('second press ignored while running',r.pos===48000,r.pos);
c=new Core();c.start(1e6,rpm(20),true,0);c.release();r=sim(c,2);ok('very quick tap does not run on',Math.abs(r.pos)<50&&!c.busy(),r.pos);
c=new Core();c.start(1e6,rpm(20),true,0);r=sim(c,4,{100:c=>c.release()});const a=c.start(8000,rpm(20),false,0);r=sim(c,6);ok('works again after a run',a&&r.pos===8000,r.pos);
c=new Core();c.start(48000,rpm(20),false,0);r=sim(c,10,{200:c=>c.stop(),201:c=>c.start(8000,rpm(20),false,0)});ok('works straight after a stop',!c.busy()&&r.off!==1);
console.log(bad?bad+' FAILED':'all passed');
process.exitCode = bad ? 1 : 0;
