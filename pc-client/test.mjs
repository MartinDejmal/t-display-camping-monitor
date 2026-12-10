import assert from 'node:assert/strict';
import { HEADER, parseCsv, prepareTrack, positionAt, correlate } from './core.mjs';
import { crc16, HistoryTransfer, downloadHistory } from './serial.mjs';
import { reportHtml, enrichedCsv } from './report.mjs';

const row = '5,60,1060,-1.25,44.30,,1,1,SHT40';
const history = HEADER + '\r\n' + row + '\r\n';
const [sample] = parseCsv(history);
assert.equal(sample.p, null);
assert.equal(sample.rh, 44.3);
const fix = (time, lat, lon, alt) => ({time,lat,lon,alt});
const segments = [[fix(1000,49,14,100),fix(1120,51,16,200),fix(1300,52,16,205)],
    [fix(1350,54,17,null),fix(1450,55,18,null)]];
const track = prepareTrack(segments, 120);
const [aligned] = correlate([sample], track, 0);
assert.equal(aligned.gps.lat, 50);
assert.equal(aligned.gps.lon, 15);
assert.equal(aligned.gps.alt, 150);
assert.equal(positionAt(track, 1200), null);
assert.equal(positionAt(track, 1320), null);
assert.equal(positionAt(track, 1300).alt, 205);
assert.equal(positionAt(track, 1400).alt, null);
assert.equal(positionAt(prepareTrack([...segments,[fix(1050,49,13,100),fix(1070,49,13,100)]], 120), 1060), null);
assert.equal(correlate([{...sample, utc:null}], track, 0)[0].gps, null);
assert.equal(correlate([{...sample, utc:null}], track, 0, 1000)[0].gps.lat, 50);
assert(enrichedCsv([aligned]).includes('50.0000000,15.0000000,150.00'));
const html = reportHtml([aligned], track, {name:'<script>',metric:'t',shift:0,gap:120});
assert(html.includes('&lt;script&gt;') && html.includes('<circle') && !html.includes('<script>'));

for (const family of ['ORIGINAL','S3']) {
    const records = Array(8).fill(row + '\r\n').join('');
    const checksum = crc16(records).toString(16).padStart(4, '0');
    let rx, closed = false, acknowledged = false;
    const port = {
        async open() {
            const encode = text => new TextEncoder().encode(text);
            this.readable = new ReadableStream({start(controller) {rx = controller;}});
            this.writable = new WritableStream({write(bytes) {
                const command = new TextDecoder().decode(bytes);
                if (command === 'x') {
                    rx.enqueue(encode('boot\r\nTDH/1 BE'));
                    rx.enqueue(encode(`GIN ${family} 123456abcdef\r\n${HEADER}\r\n${records}`));
                } else {
                    assert.equal(command, '+');
                    acknowledged = true;
                    rx.enqueue(encode(`TDH/1 END 8 ${checksum}\r\n`));
                }
            }});
        },
        async close() {closed = true;}
    };
    const result = await downloadHistory(port, () => {}, new AbortController().signal);
    assert.equal(result.rows.length, 8);
    assert(result.name.startsWith(family));
    assert(closed && acknowledged);
}
const broken = new HistoryTransfer();
broken.line('TDH/1 BEGIN S3 123456abcdef');
broken.line(HEADER);
broken.line(row);
assert.throws(() => broken.line('TDH/1 END 1 0000'), /součet/);
console.log('PC client: both device frames, batch ACK, CRC, temporal matching, gaps, ambiguous overlaps and report OK');
