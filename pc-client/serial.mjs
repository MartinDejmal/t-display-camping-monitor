import { HEADER, parseCsv } from './core.mjs';

export function crc16(text, crc = 0xffff) {
    for (let i = 0; i < text.length; i++) {
        crc ^= text.charCodeAt(i) << 8;
        for (let bit = 0; bit < 8; bit++)
            crc = ((crc << 1) ^ (crc & 0x8000 ? 0x1021 : 0)) & 0xffff;
    }
    return crc;
}

export class HistoryTransfer {
    csv = [];
    checksum = 0xffff;
    device = null;
    complete = false;

    line(raw) {
        const line = raw.replace(/\r$/, '');
        if (line.startsWith('TDH/1 ERROR')) throw Error('Logger nedokončil čtení historie: ' + line);
        if (!this.device) {
            const begin = /^TDH\/1 BEGIN (ORIGINAL|S3) ([a-f0-9]{12})$/.exec(line);
            if (begin) this.device = begin[1] + ' · ' + begin[2];
            return false;
        }
        const end = /^TDH\/1 END (\d+) ([a-f0-9]{4})$/.exec(line);
        if (end) {
            if (Number(end[1]) !== this.csv.length - 1 || parseInt(end[2], 16) !== this.checksum)
                throw Error('Počet řádků nebo kontrolní součet nesouhlasí.');
            this.complete = true;
            return false;
        }
        if (!this.csv.length ? line !== HEADER : !/^\d+,\d+,/.test(line))
            throw Error('Neočekávaná data během přenosu.');
        if (this.csv.length >= 100001) throw Error('Přenos překročil maximální počet záznamů.');
        this.csv.push(line);
        const count = this.csv.length - 1;
        if (count) this.checksum = crc16(line + '\r\n', this.checksum);
        return count > 0 && count % 8 === 0;
    }
}

export async function downloadHistory(port, progress, signal) {
    await port.open({baudRate: 115200, bufferSize: 16384});
    if (!port.readable || !port.writable) {
        await port.close().catch(() => {});
        throw Error('Sériový port se odpojil.');
    }
    const reader = port.readable.getReader();
    const writer = port.writable.getWriter();
    const encoder = new TextEncoder();
    const decoder = new TextDecoder();
    const transfer = new HistoryTransfer();
    let tail = '', lastInput = performance.now(), expired = false;
    const started = lastInput;
    const cancel = () => { reader.cancel().catch(() => {}); };
    const timer = setInterval(() => {
        if (performance.now() - lastInput > 5000 || performance.now() - started > 370000) {
            expired = true;
            cancel();
        }
    }, 250);
    signal.addEventListener('abort', cancel, {once:true});
    try {
        if (signal.aborted) throw Error('Přenos zrušen.');
        await writer.write(encoder.encode('x'));
        while (!transfer.complete) {
            const {value, done} = await reader.read();
            if (done) {
                if (signal.aborted) throw Error('Přenos zrušen.');
                if (expired && !transfer.device)
                    throw Error('Logger neodpověděl. Vyber jeho port a ověř firmware 0.7.0 nebo novější.');
                throw Error('Přenos historie byl přerušen.');
            }
            tail += decoder.decode(value, {stream:true});
            let end;
            while ((end = tail.indexOf('\n')) >= 0) {
                const line = tail.slice(0, end);
                tail = tail.slice(end + 1);
                const acknowledge = transfer.line(line);
                if (transfer.device) lastInput = performance.now();
                if (transfer.complete) break;
                if (acknowledge) {
                    await writer.write(encoder.encode('+'));
                    progress(transfer.csv.length - 1);
                }
            }
            if (tail.length > 1024) throw Error('Příliš dlouhý řádek ze sériového portu.');
        }
        const csv = transfer.csv.join('\r\n') + '\r\n';
        return {name: transfer.device, csv, rows: parseCsv(csv)};
    } finally {
        clearInterval(timer);
        signal.removeEventListener('abort', cancel);
        await reader.cancel().catch(() => {});
        reader.releaseLock();
        writer.releaseLock();
        await port.close().catch(() => {});
    }
}
