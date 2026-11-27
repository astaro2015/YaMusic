const assert=require('node:assert/strict');
let locationHistory=[], locationIndex=-1, cuePath='', feedback='', remembers=0, resumes=0;
const folderModel={folder:'/root',parentFolder:'/'};
const cueTrackModel={rows:[],clear(){this.rows=[]},append(row){this.rows.push(row)}};
const controller={normalizedLocalMusicFolder(folder){return String(folder).startsWith('/') && !String(folder).includes('missing') ? String(folder).replace(/\/$/,'')||'/' : ''},localCueTracks(folder,cue){return cue==='bad.cue'?{error:'bad'}:{tracks:[{key:'local:x',title:'x',durationMs:1}]}},rememberLocalMusicFolder(){remembers++}};
const filesView={positionViewAtBeginning(){},resumeFollowing(){resumes++}},cueView=filesView;
const Qt={BackButton:8,ForwardButton:16}; const qsTr=x=>x;
function navigate(folder){return visitLocation(folder,'')}
let canGoUp=true;
// Execute the production functions with a simulated Qt model, not a copied implementation.
const fs=require('node:fs');
const path=require('node:path');
const source=fs.readFileSync(path.join(__dirname,'../qml/Pages/LocalMusicPage.qml'),'utf8');
const start=source.indexOf('    function applyLocation');
const end=source.indexOf('    // Only the two side buttons');
assert(start>=0&&end>start);
// Direct eval shares the lexical state of the mock; tests below run in the same eval.
eval(source.slice(start,end)+`
assert(visitLocation('/root',''));assert(visitLocation('/root/a',''));assert(visitLocation('/root/b',''));
assert(navigateButton(Qt.BackButton));assert.equal(folderModel.folder,'/root/a');assert(navigateButton(Qt.ForwardButton));assert.equal(folderModel.folder,'/root/b');
assert(navigateButton(Qt.BackButton));assert(visitLocation('/root/c',''));assert(!navigateButton(Qt.ForwardButton));
assert(visitLocation('/root/c/',''));assert.equal(locationHistory.length,3);assert(!visitLocation('/missing',''));assert.equal(folderModel.folder,'/root/c');
assert(!openCue('bad.cue'));assert.equal(cuePath,'');assert.equal(locationHistory.length,3);
assert(openCue('album.cue'));assert.equal(cueTrackModel.rows.length,1);assert(moveHistory(-1));assert.equal(cuePath,'');assert(moveHistory(1));assert.equal(cuePath,'album.cue');assert(goUp());assert.equal(cuePath,'');
for(let i=0;i<250;i++)assert(visitLocation('/root/'+i,''));assert.equal(locationHistory.length,200);assert.equal(locationIndex,199);assert(resumes>0);
console.log('PASS actual extracted QML JS: back/forward, branch, dedup, invalid folder/CUE, CUE restore, parent, bounded history');
`);
