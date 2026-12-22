'use strict';
const tickPattern = /^NOVA_FRAME_TICK ([0-9]{1,16}) ([01])$/;
// undefined: unrelated channel; null: malformed/unsafe tick; object: valid tick.
// Clock order is checked by the caller against its last accepted timestamp.
function parseFrameTick(line) {
    const match = tickPattern.exec(line);
    if (!match) return /^NOVA_FRAME_TICK(?:\s|$)/.test(line) ? null : undefined;
    const us = Number(match[1]);
    return Number.isSafeInteger(us) ? {us, draw:match[2] === '1'} : null;
}
const maxIntervals = 100000;
function round(value) { return Math.round(value * 1000) / 1000; }
function frameMetrics(warmupSeconds, sampleSeconds) {
    let origin, last, start, end, lastDraw, flips = 0, drawFlips = 0;
    let invalid = false, intervals = [];
    return {
        tick(line) {
            const tick = parseFrameTick(line);
            if (tick === undefined) return false;
            if (tick === null || (last !== undefined && tick.us < last)) {
                invalid = true;
                return true;
            }
            const {us} = tick;
            if (origin === undefined) {
                origin = us;
                start = origin + warmupSeconds * 1000000;
                end = start + sampleSeconds * 1000000;
                if (!Number.isSafeInteger(end)) {
                    invalid = true;
                    return true;
                }
            }
            last = us;
            if (us < start || us >= end) return true;  // Half-open measurement window.
            flips++;
            if (tick.draw) {
                if (lastDraw !== undefined) {
                    if (intervals.length >= maxIntervals) invalid = true;
                    else intervals.push(us - lastDraw);
                }
                lastDraw = us;
                drawFlips++;
            }
            return true;
        },
        failed() { return invalid; },
        started() { return origin !== undefined; },
        covered() { return origin !== undefined && last >= end && !invalid; },
        summary() {
            const status = invalid ? 'invalid-telemetry' : origin === undefined ? 'no-flips'
                         : last < end ? 'incomplete-window' : !drawFlips ? 'no-draw-flips' : 'measured';
            intervals.sort((a,b) => a-b);
            const pct = fraction => intervals.length
                ? round(intervals[Math.ceil(fraction * intervals.length)-1] / 1000) : null;
            // "1% low" has several conventions. Here: inverse of mean wall-clock
            // interval among the slowest ceil(n / denominator) *draw-backed* flips.
            // Require at least one complete percent (or per mille) of intervals.
            const slowest = denominator => {
                if (!this.covered() || intervals.length < denominator) return null;
                const count = Math.ceil(intervals.length / denominator);
                let totalUs = 0;
                for (let i = intervals.length - count; i < intervals.length; ++i) totalUs += intervals[i];
                return {intervals:count, meanMs:round(totalUs / count / 1000),
                        equivalentHz:totalUs ? round(1000000 * count / totalUs) : null};
            };
            return { status, warmupSeconds, sampleSeconds, flips, drawFlips,
                guestFlipRateHz: this.covered() ? round(flips / sampleSeconds) : null,
                drawFlipRateHz: this.covered() ? round(drawFlips / sampleSeconds) : null,
                drawFlipIntervalCount: this.covered() ? intervals.length : null,
                drawFlipIntervalP50Ms: this.covered() ? pct(.50) : null,
                drawFlipIntervalP95Ms: this.covered() ? pct(.95) : null,
                drawFlipIntervalP99Ms: this.covered() ? pct(.99) : null,
                drawFlipSlowest1Pct: slowest(100),
                drawFlipSlowest0p1Pct: slowest(1000),
                trailingWithoutDrawMs: this.covered() ? round((end - (lastDraw ?? start)) / 1000) : null };
        },
    };
}
module.exports = {frameMetrics, parseFrameTick};
