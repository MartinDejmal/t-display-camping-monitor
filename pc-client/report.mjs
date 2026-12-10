import { wrapLon } from './core.mjs';

const format = (n, digits = 1) => new Intl.NumberFormat('cs-CZ', {maximumFractionDigits:digits}).format(n);
const escape = value => String(value).replace(/[&<>"']/g, c =>
    ({'&':'&amp;', '<':'&lt;', '>':'&gt;', '"':'&quot;', "'":'&#39;'})[c]);
const metrics = {
    t: ['Teplota', '°C', '#a34026'],
    rh: ['Vlhkost', '% RH', '#176e64'],
    p: ['Tlak', 'hPa', '#485b9c'],
    alt: ['Nadmořská výška GPS', 'm', '#576c2b']
};
const value = (row, key) => key === 'alt' ? row.gps?.alt : row[key];
const when = time => time === null ? '' : new Date(time * 1000).toLocaleString('cs-CZ');

function range(values) {
    let min = Infinity, max = -Infinity;
    for (const n of values) {
        if (!Number.isFinite(n)) continue;
        min = Math.min(min, n);
        max = Math.max(max, n);
    }
    return [min, max];
}

function plot(rows, key, maxGap) {
    const [label, unit, color] = metrics[key];
    const [min, max] = range(rows.map(row => value(row, key)));
    if (!Number.isFinite(min)) return '';
    const start = rows[0].elapsed, stop = rows.at(-1).elapsed;
    const yMin = min === max ? min - .5 : min, yMax = min === max ? max + .5 : max;
    const x = elapsed => 59 + 617 * (elapsed - start) / Math.max(1, stop - start);
    const y = n => 175 - 151 * (n - yMin) / (yMax - yMin);
    let path = '', last = null;
    for (const row of rows) {
        const n = value(row, key);
        if (!Number.isFinite(n)) { last = null; continue; }
        const px = x(row.elapsed).toFixed(1), py = y(n).toFixed(1);
        path += last !== null && row.elapsed - last <= maxGap ? `L${px} ${py}` : `M${px} ${py}h.1`;
        last = row.elapsed;
    }
    const grid = Array.from({length:5}, (_, i) => {
        const tick = yMin + i * (yMax - yMin) / 4, py = y(tick);
        const elapsed = start + i * (stop - start) / 4;
        return `<path d="M59 ${py}H676" stroke="#d8e2d9"/><text x="54" y="${py + 4}" text-anchor="end">${format(tick)}</text>
            <text x="${x(elapsed)}" y="196" text-anchor="middle">${format(elapsed / 3600, 2)} h</text>`;
    }).join('');
    return `<figure><figcaption>${label} · ${unit}</figcaption>
        <svg viewBox="0 0 720 205" role="img" aria-label="${label} podle času od začátku relace">
        <g font-size="12">${grid}</g><path d="${path}" fill="none" stroke="${color}" stroke-width="2.1" stroke-linecap="round"/></svg></figure>`;
}

function map(rows, track, key) {
    const points = track.paths.flat();
    if (!points.length) return '<p>Přidej GPX nebo TCX pro zobrazení trasy.</p>';
    const origin = points[0].lon;
    const [minLat, maxLat] = range(points.map(p => p.lat));
    const longitudeScale = Math.max(.001, Math.cos((minLat + maxLat) * Math.PI / 360));
    const lonX = lon => wrapLon(lon - origin) * longitudeScale;
    const [minX, maxX] = range(points.map(p => lonX(p.lon)));
    const scale = Math.min(640 / Math.max(maxX - minX, .00001), 315 / Math.max(maxLat - minLat, .00001));
    const x = lon => 360 + (lonX(lon) - (minX + maxX) / 2) * scale;
    const y = lat => 186 + ((minLat + maxLat) / 2 - lat) * scale;
    const trails = track.paths.map(path =>
        `<polyline points="${path.map(p => x(p.lon).toFixed(1) + ',' + y(p.lat).toFixed(1)).join(' ')}"
            fill="none" stroke="#84968e" stroke-width="2" stroke-linejoin="round"/>`).join('');
    const matched = rows.filter(row => row.gps && Number.isFinite(row[key]));
    const [min, max] = range(matched.map(row => row[key]));
    const step = Math.max(1, Math.ceil(matched.length / 3000));
    const markers = matched.filter((_, i) => i % step === 0).map(row => {
        const fraction = max === min ? .5 : (row[key] - min) / (max - min);
        const title = `${when(row.time)} · ${format(row[key], 2)} ${metrics[key][1]} · ${format(row.gps.meters / 1000, 2)} km`;
        return `<circle class="route-point" cx="${x(row.gps.lon).toFixed(1)}" cy="${y(row.gps.lat).toFixed(1)}"
            r="3" fill="hsl(${224 - 209 * fraction},69%,42%)"><title>${escape(title)}</title></circle>`;
    }).join('');
    const legend = matched.length ? `${metrics[key][0]} · modrá ${format(min,2)} → červená ${format(max,2)} ${metrics[key][1]}` :
        'Pro zvolenou veličinu nejsou na trase spárovaná měření.';
    return `<figure><figcaption>Mapa trasy · sever nahoře</figcaption>
        <svg viewBox="0 0 720 372" role="img" aria-label="Trasa a spárované vzorky">
        <rect x="1" y="1" width="718" height="370" rx="8" fill="#eef4ed" stroke="#cbd7ce"/>
        ${trails}${markers}<text x="680" y="30" text-anchor="middle" font-size="14">↑ S</text></svg>
        <p>${legend} ${step > 1 ? 'Zobrazen každý ' + step + '. bod.' : ''}</p>
        <p>${format(track.meters / 1000, 2)} km zaznamenané trasy · ${track.paths.length} úseků · bez mapového podkladu</p>
        </figure>`;
}

export function reportHtml(rows, track, options) {
    const matched = rows.filter(r => r.gps).length;
    const stamps = rows.filter(r => r.time !== null);
    const intervals = rows.slice(1).map((row, i) => row.elapsed - rows[i].elapsed)
        .filter(delta => delta > 0).sort((a,b) => a - b);
    const interval = intervals[Math.floor(intervals.length / 2)] ?? 60;
    const cards = [['Vzorky', rows.length], ['S polohou', matched + ' / ' + rows.length]];
    for (const key of ['t', 'rh', 'p']) {
        const [min, max] = range(rows.map(r => r[key]));
        if (Number.isFinite(min)) cards.push([metrics[key][0], `${format(min)} až ${format(max)} ${metrics[key][1]}`]);
    }
    let freezing = 0;
    for (let i = 1; i < rows.length; i++) {
        const a = rows[i-1], b = rows[i], dt = b.elapsed - a.elapsed;
        if (dt <= 0 || dt > interval * 1.5 || a.t === null || b.t === null) continue;
        if (a.t < 0 && b.t < 0) freezing += dt;
        else if (a.t < 0 || b.t < 0) freezing += dt * Math.min(a.t, b.t) / -Math.abs(b.t - a.t);
    }
    if (rows.some(row => row.t !== null)) cards.push(['Odhad doby pod nulou', format(freezing / 60) + ' min']);
    return `<div class="panel"><h2>${escape(options.name)} · relace ${rows[0].session}</h2>
        <div class="cards">${cards.map(([label, n]) => `<div class="stat"><strong>${n}</strong><span>${label}</span></div>`).join('')}</div>
        <p>${stamps.length ? escape(when(stamps[0].time) + ' – ' + when(stamps.at(-1).time)) : 'Relativní čas'}
        · ${rows.length - stamps.length} vzorků bez absolutního času · posun ${options.shift} s · mezera GPS max. ${options.gap} s</p></div>
        <div class="panel">${map(rows, track, options.metric)}</div>
        <div class="panel"><h2>Průběh měření</h2><div class="plots">
        ${Object.keys(metrics).map(key => plot(rows, key, interval * 1.5)).join('') || '<p>Relace neobsahuje platná měření.</p>'}
        </div></div>`;
}

export function enrichedCsv(rows) {
    const header = 'session,elapsed_s,logger_utc_epoch,aligned_utc_epoch,temperature_c,humidity_pct,pressure_hpa,latitude,longitude,elevation_m,distance_m';
    const rounded = (n, precision) => Number.isFinite(n) ? n.toFixed(precision) : '';
    const lines = rows.map(r => [r.session,r.elapsed,r.utc,r.time,r.t,r.rh,r.p,
        rounded(r.gps?.lat,7),rounded(r.gps?.lon,7),rounded(r.gps?.alt,2),rounded(r.gps?.meters,2)].join(','));
    return [header,...lines].join('\r\n') + '\r\n';
}
