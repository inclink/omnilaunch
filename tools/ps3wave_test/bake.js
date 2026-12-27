// Ps3WaveData.inc from the original:   node bake.js <ps3xmbwave folder> <Ps3WaveData.inc> [control.txt: its places after 900 frames]
global.window={};const fs=require('fs');const D=require('path').resolve(process.argv[2])+'/';
require(D+'wave-reverse.js');require(D+'background-months.js');
const w=window.PS3WaveReverse.createWave();const g=x=>{let s=Number(Math.fround(x).toPrecision(9)).toString();return (/[.e]/.test(s)?s:s+'.')+'f'};
const N=361;const rows=(a)=>{let o='';for(let i=0;i<N;i++)o+='{'+[0,1,2].map(k=>g(a[4*i+k])).join(', ')+'},'+(i%3==2?'\n    ':' ');return o.trimEnd()};
let out=`// Written by tools/ps3wave_test/bake.js from github.com/bungholesurfers/Nagare's ps3xmbwave/ (MIT, see Ps3Wave.hpp).
// The lines' start, as wave-reverse.js makes it (its own model, not the firmware's data): places and speeds.
const float kStartPlace[361][3] = {
    ${rows(w.lines.p)}
};
const float kStartSpeed[361][3] = {
    ${rows(w.lines.v)}
};
// background-months.js: each month's day and night as cubic fits, [month][red, green, blue][1, u, v, uv, u2, v2, u3, v3, u2v, uv2].
`;
for(const k of ['day','night'])out+=`const float k${k[0].toUpperCase()+k.slice(1)}Fit[12][3][10] = {\n`+window.BG_MONTH_FITS[k].map(m=>'    {'+m.map(c=>'{'+c.map(g).join(', ')+'}').join(',\n     ')+'},').join('\n')+'\n};\n';
fs.writeFileSync(process.argv[3],out);
// reference: 900 frames with the day's set, then the night's, then the music's
let s=fs.readFileSync(D+'spline-settings.js','utf8').split('window.SPLINE_SETTINGS_META')[0];eval(s);
let th=fs.readFileSync(D+'scene-themes.js','utf8');const a=th.indexOf('window.WAVE_THEMES'),b=th.indexOf('window.PARTICLE_THEME_OPTIONS');eval(th.slice(a,b));
let txt='';for(const t of ['day','night','music']){const S=Object.assign({},window.SPLINE_SETTINGS,window.WAVE_THEMES[t]);w.reset();for(let f=0;f<900;f++)w.update(S,1/60,16/9);txt+=Array.from(w.control).join(' ')+'\n';}
if(process.argv[4])fs.writeFileSync(process.argv[4],txt);
