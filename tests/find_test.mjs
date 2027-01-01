// SPDX-License-Identifier: GPL-3.0-or-later
// find() of the TypeScript client on tests/find-cases.json, the cases the Python client runs too (find_test.py): each runs a
// real stand-in for plugin-hostd. Then what the cases cannot hold: the environment and PATH the caller gives, and that the
// caller's event loop goes on while a program is stuck.
//
//   node --test tests/find_test.mjs        (make test-ts-client)
import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { setTimeout as sleep } from 'node:timers/promises';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const { find } = await import(join(ROOT, 'clients/typescript/client.mjs'));
const { cases } = JSON.parse(readFileSync(join(ROOT, 'tests/find-cases.json'), 'utf8'));

function standIn(t, body) {
  const dir = mkdtempSync(join(tmpdir(), 'find-'));
  t.after(() => rmSync(dir, { recursive: true, force: true }));
  const program = join(dir, 'plugin-hostd');
  writeFileSync(program, `#!/bin/sh\n${body}\n`, { mode: 0o755 });
  return { dir, program };
}

/** whether a process of the group runs: one that is ended and not yet reaped by init counts for none */
function groupLives(pgid) {
  return readdirSync('/proc').filter((p) => /^\d+$/.test(p)).some((p) => {
    try {
      const [state, , group] = readFileSync(`/proc/${p}/stat`, 'utf8').split(')').at(-1).trim().split(' ');
      return Number(group) === pgid && state !== 'Z';
    } catch { return false; }
  });
}

for (const c of cases) {
  test(c.name, async (t) => {
    const program = c.program ?? standIn(t, c.script).program;
    const start = performance.now();
    const got = await find({ program, timeout: (c.timeout ?? 5) * 1000 });
    const took = performance.now() - start;
    assert.deepEqual(got, { ...c.want, message: c.want.message.replace('{program}', program) });
    if (c.ends) {
      assert.ok(took < 5000, `${took} ms`);
      const pgid = Number(readFileSync(`${program}.pid`, 'utf8'));
      for (let i = 0; i < 250 && groupLives(pgid); i++) await sleep(20);
      assert.ok(!groupLives(pgid), 'the stuck program or its child still runs');
    }
  });
}

test("the environment given is the program's whole environment, and its PATH is where the default name is looked for", async (t) => {
  const { dir } = standIn(t, '[ -z "$FIND_TEST_OWN" ] && [ "$PIPEWIRE_REMOTE" = other ] && echo 7 5555 5556');
  process.env.FIND_TEST_OWN = '1';
  t.after(() => { delete process.env.FIND_TEST_OWN; });
  assert.equal((await find({ env: { PATH: dir, PIPEWIRE_REMOTE: 'other' } })).pid, 7);
  assert.equal((await find({ env: { PATH: '/nonexistent' } })).status, 'unsupported');
});

test('the caller goes on while a program is stuck', async (t) => {
  const { program } = standIn(t, 'sleep 30');
  let ticks = 0;
  const tick = setInterval(() => { ticks += 1; }, 10);
  await find({ program, timeout: 400 });
  clearInterval(tick);
  assert.ok(ticks >= 5, `${ticks} ticks`);
});
