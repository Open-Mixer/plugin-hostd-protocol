// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
/**
 * The TypeScript client on clients/fixtures/codec.json (doc/ts-client.md), and what JSON cannot carry: a number that
 * is not finite, a boolean where a number goes.
 */
import { strict as assert } from 'node:assert';
import { createHash } from 'node:crypto';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { describe, it } from 'node:test';
import { answer } from '../cli.js';
import { optionsFromEnvironment } from '../environment.js';
import { formatNumber, GroupingReason, Protocol, ProtocolError, RETRY_REASONS } from '../index.js';

const FIXTURES = new URL('../../../../fixtures/codec.json', import.meta.url);
// the grouping reasons are written by tools/grouping-reasons.py from plugin-hostd's domain plugin-hostd/grouping; these arms hold
// them to the 16 reasons frozen in clients/fixtures/grouping-reasons.txt (key, word, group), with no file of plugin-hostd
const GOLDEN = readFileSync(new URL('../../../../fixtures/grouping-reasons.txt', import.meta.url), 'utf8')
  .trim()
  .split('\n')
  .map((line) => line.split(' ') as [string, string, string]);
const { cases } = JSON.parse(readFileSync(FIXTURES, 'utf8')) as { cases: { op: string; in: unknown; expect?: unknown; error?: boolean }[] };

function clean(value: unknown): unknown {
  if (Array.isArray(value)) return value.map(clean);
  if (value && typeof value === 'object') {
    return Object.fromEntries(Object.entries(value).filter(([, v]) => v !== null && v !== undefined).map(([k, v]) => [k, clean(v)]));
  }
  return value;
}

describe('the TypeScript client on the fixtures', () => {
  const protocol = new Protocol(optionsFromEnvironment());

  it('meets every fixture', () => {
    assert.ok(cases.length > 40);
    for (const c of cases) {
      const what = `${c.op} ${JSON.stringify(c.in)}`;
      if (c.error) {
        assert.throws(() => answer(protocol, c.op, c.in), ProtocolError, what);
        continue;
      }
      const got = answer(protocol, c.op, c.in);
      if ('expect' in c) assert.deepEqual(clean(got), clean(c.expect), what);
    }
  });

  it('reads a sentence from the installed vocabulary and catalog', () => {
    assert.ok(protocol.sentence(protocol.code('reply.host.param-symbol-invalid'), 'en'));
    assert.ok(protocol.sentence(protocol.code('reply.plugin-hostd.preset-not-applied'), 'ca'));
    assert.equal(protocol.sentence(0, 'en'), null);
  });

  // #78: omx-contract 3.18.0 stores a catalog entry as an object ({text, by, source}); sentence() is the text, read
  // through omx-contract's catalog reader, and English for a machine entry made from another source sentence
  it('reads a catalog entry as its text, whatever its shape', () => {
    const name = 'reply.plugin-hostd.preset-not-applied';
    const other = 'reply.plugin-hostd.label-invalid';
    const owner = 'plugin-hostd-protocol';
    const dir = mkdtempSync(join(tmpdir(), 'catalog-shape-'));
    try {
      mkdirSync(join(dir, owner, 'catalogs'), { recursive: true });
      writeFileSync(join(dir, owner, 'catalogs', 'ca.json'), JSON.stringify({
        kind: 'catalog', owner, lang: 'ca', messages: {
          [name]: { text: "No s'ha aplicat", by: 'human' },
          [other]: { text: 'Etiqueta antiga', by: 'machine', model: 'm', source: createHash('sha256').update('not its sentence').digest('hex') },
        },
      }));
      const p = new Protocol({ ...optionsFromEnvironment(), datadir: dir });
      assert.equal(p.sentence(p.code(name), 'ca'), "No s'ha aplicat");
      assert.equal(p.sentence(p.code(other), 'ca'), p.sentence(p.code(other), 'en'));
      assert.equal(typeof p.sentence(p.code(other), 'ca'), 'string');
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });

  // plugin-hostd-protocol#26: the words of the protocol are the domain plugin-hostd-protocol, and a contract directory that holds only it
  // gives a reply code its sentence and this package as its owner
  it('reads a sentence from the domain plugin-hostd-protocol of a contract directory that holds nothing else', () => {
    const name = 'reply.plugin-hostd.no-cell';
    const dir = mkdtempSync(join(tmpdir(), 'protocol-domain-'));
    try {
      mkdirSync(join(dir, 'plugin-hostd-protocol'), { recursive: true });
      const source = new URL('../../../../../contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json', import.meta.url);
      writeFileSync(join(dir, 'plugin-hostd-protocol', 'plugin-hostd-protocol.json'), readFileSync(source));
      const doc = JSON.parse(readFileSync(source, 'utf8')) as { components: { schemas: Record<string, { oneOf: { const: string; 'x-text'?: string }[] }> } };
      const want = doc.components.schemas['PLUGIN_HOSTD_PROTOCOL_REPLY_CODES']!.oneOf.find((w) => w.const === name)!['x-text'];
      const p = new Protocol({ ...optionsFromEnvironment(), contractDirs: [dir] });
      assert.equal(p.sentence(p.code(name), 'en'), want);
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });

  // the codec reads the domains alone: a stale 3/plugin-hostd-protocol/verbs.json beside the domain, with a sentence of its
  // own, is never read
  it('never reads a stale verbs.json of the package beside the domain', () => {
    const name = 'reply.plugin-hostd.no-cell';
    const dir = mkdtempSync(join(tmpdir(), 'protocol-domain-'));
    try {
      mkdirSync(join(dir, 'plugin-hostd-protocol'), { recursive: true });
      const source = new URL('../../../../../contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json', import.meta.url);
      writeFileSync(join(dir, 'plugin-hostd-protocol', 'plugin-hostd-protocol.json'), readFileSync(source));
      const doc = JSON.parse(readFileSync(source, 'utf8')) as { components: { schemas: Record<string, { oneOf: { const: string; 'x-text'?: string; 'x-resp'?: number }[] }> } };
      const word = doc.components.schemas['PLUGIN_HOSTD_PROTOCOL_REPLY_CODES']!.oneOf.find((w) => w.const === name)!;
      mkdirSync(join(dir, '3', 'plugin-hostd-protocol'), { recursive: true });
      writeFileSync(join(dir, '3', 'plugin-hostd-protocol', 'verbs.json'), JSON.stringify({
        PLUGIN_HOSTD_PROTOCOL_REPLY_CODES: { kind: 'codes', codes: { noCell: { code: name, resp: word['x-resp'], text: { en: 'A stale sentence of the old home.' } } } },
      }));
      const p = new Protocol({ ...optionsFromEnvironment(), contractDirs: [dir] });
      assert.equal(p.sentence(p.code(name), 'en'), word['x-text']);
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });
});

describe('the replies with a shape of their own', () => {
  const protocol = new Protocol(optionsFromEnvironment());
  const data = (line: string): string[] => {
    const reply = protocol.parse(line);
    assert.equal(reply.kind, 'resp');
    return (reply as { data: string[] }).data;
  };

  it('reads a plan from the reply as it is parsed', () => {
    assert.deepEqual(protocol.readPlan(data('resp 0 1,2;3 0,0;-')), { segments: [[1, 2], [3]], cores: [[0, 0], [null]] });
  });

  it('names the reason of a plan read back, and whether to ask again', () => {
    assert.deepEqual(protocol.readPlanGet(data('resp 0 1,2;3 3:plan-refused:-544 0,0;-')).reasons, [
      { instance: 3, reason: 'plan-refused:-544', word: 'plan-refused', code: -544, name: 'reply.plugin-hostd.preset-not-applied', retry: true },
    ]);
    assert.equal(protocol.readPlanGet(data('resp 0 1 1:verdict-isolated -')).reasons[0]!.retry, false);
  });

  it('names every figure of an estimate', () => {
    assert.deepEqual(protocol.readEstimate(data('resp 0 192 24.00 - 2 1 1:-544 0 - - 3 warn ram-unknown')), {
      latency_frames: 192,
      cpu_percent: 24,
      ram_bytes: null,
      workers: 2,
      unknown_count: 1,
      members: [{ member: 1, code: -544, name: 'reply.plugin-hostd.preset-not-applied' }],
      ram_used_bytes: 0,
      ram_added_bytes: null,
      ram_budget_bytes: null,
      ram_unknown_count: 3,
      verdict: 'warn',
      reason: 'ram-unknown',
    });
  });

  it('asks again for exactly the reasons the domain declares retry', () => {
    // RETRY_REASONS is the reasons of the group retry (#67), not chosen in code
    const retry = GOLDEN.filter(([, , group]) => group === 'retry').map(([, word]) => word);
    assert.deepEqual(retry, ['no-verdict', 'plan-refused']);
    assert.deepEqual([...RETRY_REASONS], retry);
  });
});

describe("the grouping reasons are constants of the reader, held to the golden 16 reasons of plugin-hostd's domain plugin-hostd/grouping", () => {
  it("has a constant for every golden reason, named as the domain keys it, with the domain's value", () => {
    assert.equal(GOLDEN.length, 16);
    for (const [key, word] of GOLDEN) assert.equal((GroupingReason as Record<string, string>)[key], word, key);
  });

  it('has no constant that names a reason the domain does not declare', () => {
    assert.deepEqual(Object.keys(GroupingReason).sort(), GOLDEN.map(([key]) => key).sort());
    assert.deepEqual(Object.values(GroupingReason).sort(), GOLDEN.map(([, word]) => word).sort());
  });

  it('spells the two a controller branches on (sibling, plan-refused)', () => {
    assert.equal(GroupingReason.sibling, 'sibling');
    assert.equal(GroupingReason.planRefused, 'plan-refused');
  });
});

describe('numbers', () => {
  it('refuses a number that is not finite, and a boolean', () => {
    const p = new Protocol(optionsFromEnvironment());
    for (const bad of [Number.NaN, Number.POSITIVE_INFINITY, Number.NEGATIVE_INFINITY, true]) {
      assert.throws(() => p.encode('param_set_many', [3, 'gain', bad as unknown as number]), ProtocolError, String(bad));
    }
  });

  it('writes the shortest spelling that reads back to the same double', () => {
    for (const x of [0.1, 1 / 3, 2.5e-7, 123456789.125, 1e21, 5e-324, 1.7976931348623157e308, -0.000001, 1e-6, 100]) {
      assert.equal(Number(formatNumber(x)), x);
    }
  });

  it('lays it out as ECMAScript does, the layout the Python client writes', () => {
    const cases: [number, string][] = [[1, '1'], [1e20, '100000000000000000000'], [1e21, '1e+21'], [1e-6, '0.000001'],
      [1e-7, '1e-7'], [1.5e-7, '1.5e-7'], [123.456, '123.456'], [-2, '-2'], [0, '0'], [2.5e100, '2.5e+100']];
    for (const [x, want] of cases) assert.equal(formatNumber(x), want);
  });
});

describe('the installed files', () => {
  it('names a missing table', () => {
    assert.throws(() => new Protocol({ table: '/nonexistent/plugin-hostd-protocol.json' }), /\/nonexistent\/plugin-hostd-protocol\.json/);
  });
});

// #106: the thin client's port and reply cap are the table's constants, read through the codec, never a copy of its own
describe("the wire's constants are the table's", () => {
  const protocol = new Protocol(optionsFromEnvironment());
  const table = JSON.parse(readFileSync(protocol.tablePath, 'utf8')) as { constants: { name: string; value: number }[] };

  it('gives every constant the table declares, and refuses one it does not', () => {
    assert.ok(table.constants.length >= 2);
    for (const c of table.constants) assert.equal(protocol.constant(c.name), c.value);
    assert.equal(protocol.constant('message_max'), 16 * 1024 * 1024);
    assert.throws(() => protocol.constant('no_such_constant'), ProtocolError);
  });
});

// plugin-hostd-protocol#24 and #23 (D22, D23): a client compares what it decoded against the owner's names, never a
// literal it writes, and asks a refusal's transient of the code, never a list of names it keeps.
describe('the verbs and the reply codes as constants, and a code transient by its declaration', () => {
  const protocol = new Protocol(optionsFromEnvironment());
  const table = JSON.parse(readFileSync(protocol.tablePath, 'utf8')) as {
    commands: { verb: string }[];
    feedback: { line: string }[];
    reply_codes: { resp: number; code: string; transient?: boolean; leaves_no_mark?: boolean }[];
  };
  const short = (code: string): string => code.slice(code.lastIndexOf('.') + 1).replace(/-/g, '_');

  it('has a constant for every declared verb, and every constant is a declared verb', () => {
    const declared = new Set([...table.commands.map((c) => c.verb), ...table.feedback.map((f) => f.line)]);
    assert.ok(declared.has('output_set'));
    for (const verb of declared) assert.equal(protocol.verb[verb], verb);
    assert.deepEqual(new Set(Object.keys(protocol.verb)), declared);
    assert.throws(() => protocol.verb['no_such_verb'], ProtocolError);
  });

  it('has a constant for every reply code, and every constant names a declared code', () => {
    const declared = new Set(table.reply_codes.map((r) => r.code));
    for (const code of declared) assert.equal(protocol.code[short(code)], code);
    assert.deepEqual(new Set(Object.keys(protocol.code).map((n) => protocol.code[n])), declared);
    assert.equal(protocol.code['worker_spawn'], 'reply.plugin-hostd.worker-spawn');
    assert.throws(() => protocol.code['no_such_code'], ProtocolError);
    // the code's number by its name, as before
    assert.equal(protocol.code('reply.plugin-hostd.worker-spawn'), -503);
  });

  it('reads a code declared transient as transient, and one not declared so as not', () => {
    assert.ok(table.reply_codes.some((r) => r.transient === true), 'the table declares a transient code');
    for (const r of table.reply_codes) {
      assert.equal(protocol.transient(r.resp), r.transient === true, r.code);
      assert.equal(protocol.transient(r.code), r.transient === true, r.code);
    }
    assert.equal(protocol.transient(protocol.code['worker_spawn']!), true);
    assert.equal(protocol.transient(protocol.code['pin_refused']!), false);
    assert.equal(protocol.transient(protocol.code['descriptor_absent']!), false);
    assert.throws(() => protocol.transient(-99999), ProtocolError);
  });

  // the second class (plugin-hostd-protocol 0.5.11, ruled 2026-11-15): a refusal that leaves no mark on the plugin, read
  // from the table's leaves_no_mark as the Python codec's leaves_no_mark() reads it; pin-refused is in it, still not transient
  it('reads a code declared to leave no mark as leaving none, and pin-refused as one that is still not transient', () => {
    assert.ok(table.reply_codes.some((r) => r.leaves_no_mark === true), 'the table declares a code that leaves no mark');
    for (const r of table.reply_codes) {
      assert.equal(protocol.leavesNoMark(r.resp), r.leaves_no_mark === true, r.code);
      assert.equal(protocol.leavesNoMark(r.code), r.leaves_no_mark === true, r.code);
    }
    assert.equal(protocol.leavesNoMark(protocol.code['pin_refused']!), true);
    assert.equal(protocol.transient(protocol.code['pin_refused']!), false);
    assert.equal(protocol.leavesNoMark(protocol.code['descriptor_absent']!), false);
    assert.throws(() => protocol.leavesNoMark(-99999), ProtocolError);
  });
});
