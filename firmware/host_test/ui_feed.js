// Feeds 'R' lines made by the web app's own resultLine() (js/device.js) into the firmware's command handling (host_ui feed)
// and checks the board's screen shows them as intended. Usage: node ui_feed.js /tmp/tdr_ui
const fs = require('fs'), os = require('os'), path = require('path'), { spawnSync } = require('child_process');
const D = require(path.join(__dirname, '../../js/device.js'));
const cases = [
  [['Open circuit', '9.31 m', '30.5 ft'], 'Open circuit|9.31 m|30.5 ft'],
  [['Short circuit', 'Connector', 'At the board end'], 'Short circuit|Connector|At the board end'],
  [['No cable detected', 'No cable', 'Hold measure button'], 'No cable detected|No cable|Hold measure button'],
  [['WARNING', 'Saturated', 'Result not valid'], 'WARNING|Saturated|Result not valid'],
  [['High resistance', '12.34 m', '40.5 ft'], 'High resistance|12.34 m|40.5 ft'],
  [['No fault found', 'OK', 'BENCH_CABLE'], 'No fault found|OK|BENCH_CABLE'],
  [['A label longer than the screen', 'Short|circuit', 'Ω ± µ note'], 'A label longer than t|Short/circ|note'],
];
let bad = 0;
for (const [lines, want] of cases) {
  const f = path.join(os.tmpdir(), 'tdr_rline.txt'); fs.writeFileSync(f, D.resultLine(lines));
  const r = spawnSync(process.argv[2], ['feed', f], { stdio: ['ignore', 'ignore', 'pipe'] }), out = String(r.stderr);
  const m = /SHOWN:(.*)/.exec(out), got = r.status === 0 && m ? m[1] : 'exit ' + r.status + ' ' + out.trim();
  if (got !== want) { bad++; console.log('FAIL', JSON.stringify(lines), '-> screen', JSON.stringify(got), 'expected', JSON.stringify(want)); }
}
console.log(bad ? bad + ' screen lines wrong' : 'web app result lines show on the board screen as intended (' + cases.length + ' cases)');
process.exit(bad ? 1 : 0);
