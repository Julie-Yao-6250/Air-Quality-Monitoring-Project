#!/usr/bin/env node
// Rewrites existing T28 CSV logs so every row carries an explicit local timestamp.
//   received_local: 2026-12-04T01:13:41-08:00   (ISO 8601 with UTC offset, derived from received_utc)
//   tz:             PST / PDT
// Safe to run more than once: files that already have the "tz" column are skipped.
// Usage: node migrate-csv-local-time.js [log_dir] [time_zone]
//   defaults: $T28_LOG_DIR or /data/logs, $TZ or America/Los_Angeles
const fs = require('fs'), path = require('path');
const dir = process.argv[2] || process.env.T28_LOG_DIR || '/data/logs';
const tz = process.argv[3] || process.env.TZ || 'America/Los_Angeles';

function localStamp(date) {
  const parts = Object.fromEntries(new Intl.DateTimeFormat('en-US', {
    timeZone: tz, hourCycle: 'h23', year: 'numeric', month: '2-digit', day: '2-digit',
    hour: '2-digit', minute: '2-digit', second: '2-digit', timeZoneName: 'shortOffset'
  }).formatToParts(date).map(p => [p.type, p.value]));
  const m = /GMT([+-])(\d{1,2})(?::(\d{2}))?/.exec(parts.timeZoneName) || [];
  const offset = m[1] ? m[1] + m[2].padStart(2, '0') + ':' + (m[3] || '00') : '+00:00';
  const abbr = new Intl.DateTimeFormat('en-US', {timeZone: tz, timeZoneName: 'short'})
    .formatToParts(date).find(p => p.type === 'timeZoneName').value;
  return [`${parts.year}-${parts.month}-${parts.day}T${parts.hour}:${parts.minute}:${parts.second}${offset}`, abbr];
}

let changed = 0;
for (const name of fs.readdirSync(dir).filter(f => /^t28-[a-z0-9-]+\.csv$/.test(f)).sort()) {
  const file = path.join(dir, name);
  const lines = fs.readFileSync(file, 'utf8').split('\n');
  const header = lines[0].split(',');
  if (header[0] !== 'received_utc' || header.includes('tz')) { console.log('skip', name); continue; }
  const hasLocal = header[1] === 'received_local';
  const out = [['received_utc', 'received_local', 'tz', ...header.slice(hasLocal ? 2 : 1)].join(',')];
  for (const line of lines.slice(1)) {
    if (!line.trim()) continue;
    const cols = line.split(',');           // first two columns never contain commas
    const d = new Date(cols[0]);
    if (isNaN(d)) throw new Error(`${name}: bad timestamp "${cols[0]}"`);
    const [local, abbr] = localStamp(d);
    out.push([cols[0], local, abbr, ...cols.slice(hasLocal ? 2 : 1)].join(','));
  }
  fs.copyFileSync(file, file + '.bak');
  fs.writeFileSync(file + '.tmp', out.join('\n') + '\n');
  fs.renameSync(file + '.tmp', file);
  console.log(`migrated ${name}: ${out.length - 1} rows (backup ${name}.bak)`);
  changed++;
}
console.log(`done, ${changed} file(s) changed, time zone ${tz}`);
