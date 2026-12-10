export const HEADER = 'session,elapsed_s,utc_epoch,temperature_c,humidity_pct,pressure_pa,sensor_ok,humidity_available,sensor_type';
const number = value => value == null || !String(value).trim() ? null : Number(value);
const finite = value => Number.isFinite(value) ? value : null;

export function parseCsv(text) {
    const [header, ...lines] = text.replace(/^\uFEFF/, '').trimEnd().split(/\r?\n/);
    if (header !== HEADER) throw Error('Soubor nemá hlavičku CSV loggeru.');
    return lines.filter(Boolean).map((line, i) => {
        const fields = line.split(',');
        const [session, elapsed, utc, t, rh, pa] = fields.slice(0, 6).map(number);
        const valid = fields[6] === '1';
        if (fields.length !== 9 || !Number.isSafeInteger(session) || session < 0 ||
            !Number.isSafeInteger(elapsed) || elapsed < 0 ||
            (utc !== null && (!Number.isSafeInteger(utc) || utc < 0)) ||
            !['0', '1'].includes(fields[6]) || !['0', '1'].includes(fields[7]) ||
            (valid && !Number.isFinite(t))) throw Error('Neplatný řádek CSV ' + (i + 2));
        return { session, elapsed, utc: utc || null, t: valid ? t : null,
            rh: valid && fields[7] === '1' ? finite(rh) : null,
            p: valid && pa > 0 ? pa / 100 : null };
    });
}

function child(node, name) {
    return [...node.children].find(element => element.localName === name);
}
const content = (node, name) => node && child(node, name)?.textContent;
function timestamp(value) {
    return value && /(?:Z|[+-]\d\d:\d\d)$/i.test(value.trim())
        ? finite(Date.parse(value.trim()) / 1000) : null;
}

export function parseTrack(xml, Parser = DOMParser) {
    if (/<!DOCTYPE/i.test(xml)) throw Error('GPX/TCX s deklarací DTD není podporován.');
    const document = new Parser().parseFromString(xml, 'application/xml');
    const root = document.documentElement;
    const gpx = root.localName === 'gpx';
    if (!gpx && root.localName !== 'TrainingCenterDatabase') throw Error('Neplatný soubor GPX nebo TCX.');
    const segmentTag = gpx ? 'trkseg' : 'Track';
    const pointTag = gpx ? 'trkpt' : 'Trackpoint';
    const segments = [];
    for (const segment of root.getElementsByTagNameNS('*', segmentTag)) {
        let run = [];
        for (const point of segment.children) {
            if (point.localName !== pointTag) continue;
            const position = child(point, 'Position');
            const lat = finite(number(gpx ? point.getAttribute('lat') : content(position, 'LatitudeDegrees')));
            const lon = finite(number(gpx ? point.getAttribute('lon') : content(position, 'LongitudeDegrees')));
            const alt = finite(number(content(point, gpx ? 'ele' : 'AltitudeMeters')));
            const time = timestamp(content(point, gpx ? 'time' : 'Time'));
            if (lat === null || lon === null || Math.abs(lat) > 90 || Math.abs(lon) > 180) {
                if (run.length) segments.push(run);
                run = [];
            } else run.push({lat, lon, alt, time});
        }
        if (run.length) segments.push(run);
    }
    if (!segments.length) throw Error('V souboru nejsou zaznamenané body trasy s polohou.');
    return segments;
}

function distance(a, b) {
    const rad = Math.PI / 180;
    const h = Math.sin((b.lat - a.lat) * rad / 2) ** 2 +
        Math.cos(a.lat * rad) * Math.cos(b.lat * rad) * Math.sin((b.lon - a.lon) * rad / 2) ** 2;
    return 12742000 * Math.asin(Math.sqrt(Math.min(1, h)));
}

export function prepareTrack(segments, maxGap) {
    let meters = 0;
    const byTime = new Map(), spans = [], paths = [];
    for (const segment of segments) {
        let path = [];
        for (const point of segment) {
            const last = path.at(-1);
            if (last && last.time !== null && point.time !== null &&
                (point.time < last.time || point.time - last.time > maxGap)) {
                paths.push(path);
                path = [];
            } else if (last) meters += distance(last, point);
            const next = {...point, meters};
            path.push(next);
            if (point.time !== null) byTime.set(point.time, byTime.has(point.time) ? null : next);
            if (path.length > 1 && last.time !== null && point.time !== null && point.time > last.time)
                spans.push({start: last, end: next});
        }
        if (path.length) paths.push(path);
    }
    spans.sort((a,b) => a.start.time - b.start.time);
    const endMax = [];
    for (const span of spans) endMax.push(Math.max(endMax.at(-1) ?? -Infinity, span.end.time));
    return {paths, byTime, spans, endMax, meters};
}

export const wrapLon = lon => ((lon + 540) % 360) - 180;
export function positionAt(track, time) {
    if (time === null) return null;
    let lo = 0, hi = track.spans.length;
    while (lo < hi) {
        const mid = (lo + hi) >>> 1;
        if (track.spans[mid].start.time < time) lo = mid + 1;
        else hi = mid;
    }
    let hit = track.byTime.get(time);
    if (hit === null) return null; // Duplicate timed fixes are ambiguous.
    for (let i = lo - 1; i >= 0 && track.endMax[i] > time; --i) {
        const {start:a, end:b} = track.spans[i];
        if (time >= b.time) continue;
        if (hit) return null; // Overlapping recordings must not pick an arbitrary route.
        const f = (time - a.time) / (b.time - a.time);
        hit = {lat: a.lat + f * (b.lat - a.lat), lon: wrapLon(a.lon + f * wrapLon(b.lon - a.lon)),
            alt: a.alt === null || b.alt === null ? null : a.alt + f * (b.alt - a.alt),
            meters: a.meters + f * (b.meters - a.meters)};
    }
    return hit ?? null;
}

export function correlate(rows, track, shift, anchor = null) {
    return rows.map(row => {
        const utc = (row.utc ?? (anchor === null ? null : anchor + row.elapsed));
        const time = utc === null ? null : utc + shift;
        return {...row, time, gps: positionAt(track, time)};
    });
}
