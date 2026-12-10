import { parseCsv, parseTrack, prepareTrack, correlate } from './core.mjs';
import { downloadHistory } from './serial.mjs';
import { reportHtml, enrichedCsv } from './report.mjs';

const $ = id => document.getElementById(id);
const datasets = new Map(), tracks = [];
let current = null, controller = null;
const status = (message, error = false) => {
    $('status').textContent = message;
    $('status').classList.toggle('error', error);
};
const choice = (select, options, selected) => {
    select.replaceChildren(...options.map(([id, name]) => new Option(name, id)));
    if (options.some(([id]) => id === selected)) select.value = selected;
};
const run = async action => {
    try { await action(); }
    catch (error) {
        status(error.name === 'NotFoundError' ? 'Výběr portu byl zrušen.' : error.message, error.name !== 'NotFoundError');
    }
};

function register(source, key) {
    if (!source.rows.length) throw Error('Historie zatím neobsahuje žádná měření.');
    const sessions = new Map();
    for (const row of source.rows) {
        if (!sessions.has(row.session)) sessions.set(row.session, []);
        sessions.get(row.session).push(row);
    }
    for (const rows of sessions.values()) rows.sort((a,b) => a.elapsed - b.elapsed);
    datasets.set(key, {...source, sessions});
    return key;
}

function selectDataset(key) {
    choice($('dataset'), [...datasets].map(([id, source]) => [id, source.name]), key);
    const source = datasets.get($('dataset').value);
    const sessions = [...source.sessions].sort(([a],[b]) => b - a);
    choice($('session'), sessions.map(([id, rows]) => [String(id), `Relace ${id} · ${rows.length} vzorků`]));
    $('options').hidden = false;
    resetAlignment();
}

function resetAlignment() {
    $('shift').value = '0';
    $('anchor').value = '';
    render();
}

function render() {
    current = null;
    $('output').replaceChildren();
    const source = datasets.get($('dataset').value);
    if (!source) return;
    const rows = source.sessions.get(Number($('session').value));
    const shift = $('shift').valueAsNumber, gap = $('gap').valueAsNumber;
    if (!Number.isSafeInteger(shift) || Math.abs(shift) > 8640000 || !Number.isInteger(gap) || gap < 1 || gap > 3600)
        throw Error('Zadej posun v celých sekundách (nejvýše ±100 dní) a mezeru GPS 1–3600 s.');
    const input = $('anchor').value.trim();
    const anchor = input ? Date.parse(input) / 1000 : null;
    if (input && (!Number.isFinite(anchor) || !/(Z|[+-]\d\d:\d\d)$/i.test(input)))
        throw Error('Začátek zadej ve formátu ISO 8601 s časovým pásmem.');
    const track = prepareTrack(tracks, gap);
    const aligned = correlate(rows, track, shift, anchor);
    const html = reportHtml(aligned, track, {name: source.name, shift, gap, metric: $('metric').value});
    $('output').innerHTML = html;
    current = {source, aligned, html};
}

function save(name, content, type) {
    const url = URL.createObjectURL(new Blob([content], {type}));
    const link = document.createElement('a');
    link.href = url;
    link.download = name;
    link.click();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
}

if (!navigator.serial) {
    $('serial').disabled = true;
    status('Pro přímé USB stažení otevři tuto stránku v Chrome nebo Edge na localhostu. Import CSV funguje i bez Web Serial.');
}
$('serial').onclick = () => run(async () => {
    $('serial').disabled = true;
    try {
        const port = await navigator.serial.requestPort();
        controller = new AbortController();
        $('cancel').hidden = false;
        status('Čtu historii…');
        let lastUpdate = 0;
        const source = await downloadHistory(port, count => {
            if (performance.now() - lastUpdate > 200) {
                status(`Čtu historii… ${count} záznamů`);
                lastUpdate = performance.now();
            }
        }, controller.signal);
        const key = register(source, source.name);
        selectDataset(key);
        status(`Načteno ${source.rows.length} záznamů z ${source.name}.`);
    } finally {
        controller = null;
        $('cancel').hidden = true;
        $('serial').disabled = false;
    }
});
$('cancel').onclick = () => controller?.abort();
$('csv').onchange = () => run(async () => {
    let key;
    for (const file of $('csv').files) {
        if (file.size > 12_000_000) throw Error('CSV překračuje limit 12 MB.');
        const csv = await file.text();
        key = register({name:file.name, csv, rows:parseCsv(csv)}, 'csv:' + file.name + ':' + file.lastModified);
        selectDataset(key);
    }
    if (key) status(`Načteno ${datasets.get(key).rows.length} záznamů.`);
    $('csv').value = '';
});
$('gps').onchange = () => run(async () => {
    const files = [...$('gps').files];
    if (!files.length) return;
    if (files.reduce((total, file) => total + file.size, 0) > 40_000_000)
        throw Error('Soubory trasy dohromady překračují limit 40 MB.');
    const paths = [];
    for (const file of files) paths.push(...parseTrack(await file.text()));
    tracks.splice(0, tracks.length, ...paths);
    const points = paths.flat();
    $('tracks').textContent = `${files.map(f => f.name).join(' · ')} · ${points.length} GPS bodů, z toho ${points.filter(p => p.time !== null).length} s časem.`;
    render();
});
$('dataset').onchange = () => run(() => selectDataset($('dataset').value));
$('session').onchange = () => run(resetAlignment);
$('update').onclick = $('metric').onchange = () => run(render);
$('raw').onclick = () => {
    if (current) save('tdisplay-history.csv', current.source.csv, 'text/csv;charset=utf-8');
};
$('enriched').onclick = () => run(() => {
    render();
    if (current) save('tdisplay-gps.csv', enrichedCsv(current.aligned), 'text/csv;charset=utf-8');
});
$('report').onclick = () => run(async () => {
    render();
    if (!current) return;
    const {html} = current;
    const response = await fetch('./style.css');
    if (!response.ok) throw Error('Styly reportu nelze načíst.');
    const style = await response.text();
    save('tdisplay-report.html', `<!doctype html><html lang="cs"><meta charset="utf-8">
        <meta name="viewport" content="width=device-width, initial-scale=1"><title>Report z výletu</title>
        <style>${style}</style><main><header><h1>Report z výletu</h1></header><article>${html}</article></main></html>`,
        'text/html;charset=utf-8');
});
