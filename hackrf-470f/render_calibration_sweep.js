#!/usr/bin/env node
/*
 * Render reference-receiver frequency measurements as a standalone SVG.
 * Input CSV: freqoff_steps,carrier_error_khz[,note]
 * carrier_error_khz is measured_carrier - intended_carrier.
 */
const fs = require('node:fs');

const [input, output] = process.argv.slice(2);
if (!input || !output) {
  console.error('Usage: node render_calibration_sweep.js measurements.csv calibration-sweep.svg');
  process.exit(2);
}

const rows = fs.readFileSync(input, 'utf8').split(/\r?\n/)
  .filter(line => line.trim() && !line.trim().startsWith('#'))
  .slice(1)
  .map(line => line.split(',').map(value => value.trim()))
  .map(([steps, error, note = '']) => ({steps: Number(steps), error: Number(error), note}))
  .filter(row => Number.isFinite(row.steps) && Number.isFinite(row.error));
if (rows.length < 2) throw new Error('At least two numeric measurements are required.');

const svgEscape = value => value.replace(/[&<>"']/g, char => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&apos;'}[char]));
const width = 1200, height = 700, left = 128, right = 72, top = 124, bottom = 92;
const plotWidth = width - left - right, plotHeight = height - top - bottom;
const stepPad = 4;
const minStep = Math.floor(Math.min(...rows.map(row => row.steps)) - stepPad);
const maxStep = Math.ceil(Math.max(...rows.map(row => row.steps)) + stepPad);
const peakError = Math.max(5, ...rows.map(row => Math.abs(row.error)));
const errorLimit = Math.ceil(peakError / 5) * 5;
const x = value => left + (value - minStep) * plotWidth / (maxStep - minStep);
const y = value => top + (errorLimit - value) * plotHeight / (2 * errorLimit);
const xTicks = 5, yTicks = 6;

let sumX = 0, sumY = 0, sumXX = 0, sumXY = 0;
for (const row of rows) { sumX += row.steps; sumY += row.error; sumXX += row.steps ** 2; sumXY += row.steps * row.error; }
const denominator = rows.length * sumXX - sumX ** 2;
const slope = denominator ? (rows.length * sumXY - sumX * sumY) / denominator : 0;
const intercept = (sumY - slope * sumX) / rows.length;
const zeroStep = slope ? -intercept / slope : NaN;

let grid = '';
for (let i = 0; i <= xTicks; ++i) {
  const value = minStep + i * (maxStep - minStep) / xTicks;
  const px = x(value);
  grid += `<line class="grid" x1="${px}" y1="${top}" x2="${px}" y2="${top + plotHeight}"/><text class="tick" x="${px}" y="${height - 58}" text-anchor="middle">${value.toFixed(0)}</text>`;
}
for (let i = 0; i <= yTicks; ++i) {
  const value = -errorLimit + i * 2 * errorLimit / yTicks;
  const py = y(value);
  grid += `<line class="${Math.abs(value) < 0.001 ? 'zero' : 'grid'}" x1="${left}" y1="${py}" x2="${left + plotWidth}" y2="${py}"/><text class="tick" x="${left - 14}" y="${py + 5}" text-anchor="end">${value.toFixed(0)}</text>`;
}
const fitPath = `M ${x(minStep).toFixed(1)} ${y(slope * minStep + intercept).toFixed(1)} L ${x(maxStep).toFixed(1)} ${y(slope * maxStep + intercept).toFixed(1)}`;
const points = rows.map(row => `<circle class="point" cx="${x(row.steps).toFixed(1)}" cy="${y(row.error).toFixed(1)}" r="7"><title>${svgEscape(`${row.steps} steps, ${row.error.toFixed(2)} kHz ${row.note}`)}</title></circle>`).join('');
const zeroLabel = Number.isFinite(zeroStep) ? `Estimated zero-error setting: ${zeroStep.toFixed(1)} steps` : 'No usable fitted zero crossing';

fs.writeFileSync(output, `<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}" viewBox="0 0 ${width} ${height}" role="img" aria-label="CC1101 frequency calibration sweep">
<style>.bg{fill:#f8fafc}.panel{fill:#fff;stroke:#d9e2ec;stroke-width:1.5}.grid{stroke:#e7edf3;stroke-width:1}.zero{stroke:#dc5c5c;stroke-width:1.7}.axis{stroke:#52616b;stroke-width:1.4}.title{fill:#14213d;font:700 25px system-ui,sans-serif}.subtitle,.tick,.note{fill:#52616b;font:14px system-ui,sans-serif}.fit{fill:none;stroke:#59a0a9;stroke-width:3;stroke-dasharray:8 7}.point{fill:#1666d9;stroke:#fff;stroke-width:3}.badge{fill:#eef4ff;stroke:#b9d0ff}.badgetext{fill:#2157a8;font:600 14px system-ui,sans-serif}</style>
<rect class="bg" width="100%" height="100%"/><text class="title" x="56" y="55">CC1101 frequency calibration sweep</text><text class="subtitle" x="56" y="81">Reference-receiver measurements. Error = measured carrier − intended carrier.</text>
<rect class="panel" x="56" y="102" width="1088" height="540" rx="14"/><rect class="badge" x="${left}" y="${top - 18}" width="${Math.max(270, zeroLabel.length * 7.4)}" height="32" rx="10"/><text class="badgetext" x="${left + 14}" y="${top + 3}">${svgEscape(zeroLabel)}</text>
${grid}<line class="axis" x1="${left}" y1="${top}" x2="${left}" y2="${top + plotHeight}"/><line class="axis" x1="${left}" y1="${top + plotHeight}" x2="${left + plotWidth}" y2="${top + plotHeight}"/><path class="fit" d="${fitPath}"/>${points}
<text class="note" x="${left + plotWidth / 2}" y="${height - 26}" text-anchor="middle">Signed FSCTRL0.FREQOFF setting (1 step = 1.586914 kHz at 26 MHz)</text><text class="note" x="26" y="${top + plotHeight / 2}" transform="rotate(-90 26 ${top + plotHeight / 2})" text-anchor="middle">Carrier error (kHz)</text><text class="note" x="${left + plotWidth - 4}" y="${top + 20}" text-anchor="end">Dashed line: least-squares fit of ${rows.length} measurement(s)</text>
</svg>\n`);
