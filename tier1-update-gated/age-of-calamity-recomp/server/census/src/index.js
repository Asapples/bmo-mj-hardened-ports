// The player count of AgeOfCalamityRecomp. Each running game says hello every 5 minutes (runtime/census.c) with a
// number it draws at start, its system, its version, its average fps and its resolution; Cloudflare adds the
// country. No address is kept. GET /v1/census (X-Key: the CENSUS_KEY secret) is what tools/monitor shows.
import { DurableObject } from "cloudflare:workers";

const HELLO =
  /^([0-9a-f]{32}) (windows|linux|steamdeck) ([0-9A-Za-z.\-]{1,24}) (\d{1,3}) (\d{3,5})x(\d{3,5}) (\d{2,3})$/;
const MAX_BODY = 160;
const PLAYER_SECONDS = 330; // a game that missed one hello still counts
const STEP_SECONDS = 600; // one history point every 10 minutes
const HISTORY_POINTS = 7 * 24 * 6; // 7 days
const DAYS_KEPT = 30;
const MAX_SESSIONS = 60;

const now = () => Math.floor(Date.now() / 1000);
const day = (seconds) => new Date(seconds * 1000).toISOString().slice(0, 10);
const text = (status, body = "") => new Response(body, { status, headers: { "Content-Type": "text/plain" } });

function sameText(a, b) {
  const left = new TextEncoder().encode(a);
  const right = new TextEncoder().encode(b);
  let difference = left.length ^ right.length;
  for (let i = 0; i < left.length; i++) {
    difference |= left[i] ^ (right[i % Math.max(right.length, 1)] ?? 0);
  }
  return difference === 0;
}

function tally(players, name) {
  const counts = {};
  for (const p of players) {
    const key = name(p);
    counts[key] = (counts[key] ?? 0) + 1;
  }
  return counts;
}

export class Census extends DurableObject {
  async hello(player) {
    const key = `p:${player.id}`;
    const known = await this.ctx.storage.get(key);
    const at = now();
    const { id, ...fields } = player;
    await this.ctx.storage.put(key, { ...fields, at, first: known?.first ?? at });
    if (!known) {
      const dayKey = `d:${day(at)}`;
      const today = (await this.ctx.storage.get(dayKey)) ?? { launches: 0, peak: 0 };
      today.launches++;
      await this.ctx.storage.put(dayKey, today);
    }
    if ((await this.ctx.storage.getAlarm()) === null) {
      await this.ctx.storage.setAlarm((Math.floor(at / STEP_SECONDS) + 1) * STEP_SECONDS * 1000);
    }
  }

  // the games seen in the last PLAYER_SECONDS; older ones are forgotten
  async live() {
    const stale = [];
    const players = [];
    const limit = now() - PLAYER_SECONDS;
    for (const [key, value] of await this.ctx.storage.list({ prefix: "p:" })) {
      if (value.at < limit) stale.push(key);
      else players.push(value);
    }
    for (let i = 0; i < stale.length; i += 128) {
      await this.ctx.storage.delete(stale.slice(i, i + 128));
    }
    return players;
  }

  // the peaks of the day and of all time
  async peaks(count) {
    const at = now();
    const dayKey = `d:${day(at)}`;
    const today = (await this.ctx.storage.get(dayKey)) ?? { launches: 0, peak: 0 };
    if (count > today.peak) {
      today.peak = count;
      await this.ctx.storage.put(dayKey, today);
    }
    let record = (await this.ctx.storage.get("record")) ?? { peak: 0, at: 0 };
    if (count > record.peak) {
      record = { peak: count, at };
      await this.ctx.storage.put("record", record);
    }
    return { today, record };
  }

  async alarm() {
    const players = await this.live();
    const step = Math.floor(now() / STEP_SECONDS);
    await this.ctx.storage.put(`h:${step}`, players.length);
    await this.peaks(players.length);
    const old = [];
    for (const key of (await this.ctx.storage.list({ prefix: "h:" })).keys()) {
      if (Number(key.slice(2)) <= step - HISTORY_POINTS) old.push(key);
    }
    const firstDay = day(now() - DAYS_KEPT * 86400);
    for (const key of (await this.ctx.storage.list({ prefix: "d:" })).keys()) {
      if (key.slice(2) < firstDay) old.push(key);
    }
    for (let i = 0; i < old.length; i += 128) {
      await this.ctx.storage.delete(old.slice(i, i + 128));
    }
    if (players.length > 0) {
      await this.ctx.storage.setAlarm((step + 1) * STEP_SECONDS * 1000);
    }
  }

  async report() {
    const players = await this.live();
    const { today, record } = await this.peaks(players.length);
    const bands = { "<30": 0, "30-44": 0, "45-59": 0, "60-89": 0, "90-119": 0, "120+": 0 };
    const measured = players.filter((p) => p.fps > 0);
    for (const p of measured) {
      const f = p.fps;
      bands[f < 30 ? "<30" : f < 45 ? "30-44" : f < 60 ? "45-59" : f < 90 ? "60-89" : f < 120 ? "90-119" : "120+"]++;
    }
    const step = Math.floor(now() / STEP_SECONDS);
    const stored = await this.ctx.storage.list({ prefix: "h:" });
    const history = [];
    for (let s = step - HISTORY_POINTS + 1; s <= step; s++) {
      history.push(s === step ? players.length : (stored.get(`h:${s}`) ?? 0));
    }
    const days = [];
    for (const [key, value] of await this.ctx.storage.list({ prefix: "d:" })) {
      days.push({ day: key.slice(2), launches: value.launches, peak: value.peak });
    }
    const at = now();
    const sessions = players
      .map((p) => ({
        country: p.country,
        system: p.system,
        version: p.version,
        fps: p.fps,
        resolution: `${p.w}x${p.h}`,
        scale: p.scale,
        minutes: Math.floor((at - p.first) / 60),
      }))
      .sort((a, b) => b.minutes - a.minutes)
      .slice(0, MAX_SESSIONS);
    return {
      players: players.length,
      fps: measured.length ? Math.round(measured.reduce((s, p) => s + p.fps, 0) / measured.length) : 0,
      bands,
      systems: tally(players, (p) => p.system),
      versions: tally(players, (p) => p.version),
      countries: tally(players, (p) => p.country),
      resolutions: tally(players, (p) => `${p.w}x${p.h}`),
      scales: tally(players, (p) => String(p.scale)),
      today,
      days: days.slice(-14),
      record,
      step: STEP_SECONDS,
      history,
      sessions,
    };
  }
}

const census = (env) => env.CENSUS.get(env.CENSUS.idFromName("all"));

export default {
  async fetch(request, env) {
    const { pathname } = new URL(request.url);
    if (pathname === "/v1/census") {
      const key = request.headers.get("X-Key") ?? "";
      if (request.method !== "GET" || !env.CENSUS_KEY || !sameText(key, env.CENSUS_KEY)) {
        return text(404);
      }
      return Response.json(await census(env).report(), { headers: { "Cache-Control": "no-store" } });
    }
    if (pathname === "/v1/hello") {
      const address = request.headers.get("CF-Connecting-IP") ?? "unknown";
      const { success } = await env.HELLO_LIMIT.limit({ key: address });
      if (!success) return text(429);
      if (request.method !== "POST") return text(405);
      const hello = HELLO.exec((await request.text()).slice(0, MAX_BODY).trim());
      if (!hello) return text(400);
      const country = /^[A-Z]{2}$/.test(request.cf?.country ?? "") ? request.cf.country : "XX";
      await census(env).hello({
        id: hello[1],
        system: hello[2],
        version: hello[3],
        fps: Math.min(Number(hello[4]), 999),
        w: Number(hello[5]),
        h: Number(hello[6]),
        scale: Number(hello[7]),
        country,
      });
      return text(204);
    }
    return text(404);
  },
};
