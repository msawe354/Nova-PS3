'use strict';
const assert=require('node:assert/strict');
// Scan every pixel of the first completed guest scanout, not a host-drawn overlay.
function checkOpenTriangle(b,id) {
    assert.equal(b.subarray(0,2).toString(),'BM');assert.equal(b.readUInt32LE(10),54);
    assert.equal(b.readInt32LE(18),128);assert.equal(b.readInt32LE(22),-72);
    assert.equal(b.readUInt16LE(28),32);assert.equal(b.length,54+128*72*4);
    const bg=0xff102030,color=[0xffff0000,0xff00ff00,0xff0000ff][id],center=[32,96,64][id];
    let filled=0,lo=128,hi=-1;
    for(let i=0;i<128*72;i++) {
        const pix=b.readUInt32LE(54+4*i);
        if(pix===bg) continue;
        assert.equal(pix,color);
        filled++;lo=Math.min(lo,i%128);hi=Math.max(hi,i%128);
    }
    assert.ok(filled>=1250 && filled<=1340,'unexpected triangle area: '+filled);
    assert.ok(lo>=center-25 && lo<=center-22 && hi>=center+21 && hi<=center+24);
    assert.equal(b.readUInt32LE(54+4*(36*128+center)),color);
}
module.exports={checkOpenTriangle};
