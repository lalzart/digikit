// Check the combined OS 1.17 plan against its source manifests. A retarget is a patch
// without a trampoline, so looking only at plan.hooks misses direct preview.
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { parse } from 'smol-toml';

const readToml = (file) => parse(readFileSync(new URL(file, import.meta.url), 'utf8'));
const one = (items, matches, label) => {
  const found = items.filter(matches);
  assert.equal(found.length, 1, 'Expected one ' + label + ', found ' + found.length);
  return found[0];
};

// Some shared services reserve a group, not each member individually.
const grouped = new Map([
  ['dsp.voice.hook.render_entry', 'dsp.voice.hook'],
  ['dsp.frame.hook.frame_rx.unpack_call_a', 'dsp.voice.hook'],
  ['dsp.frame.hook.frame_rx.unpack_call_b', 'dsp.voice.hook'],
  ['dsp.fx.hook.entry', 'dsp.fx.hook'],
  ['dsp.fx.hook.send', 'dsp.fx.send_hook'],
  ['cf.param.hook.value_class', 'cf.params.sites'],
  ['cf.machine.hook.dispatch', 'cf.machines.sites'],
]);

function checkBranch(patch, bytes, target, call) {
  assert.equal(bytes.length, patch.len, patch.what);
  if (patch.cpu === 'cf') {
    assert.equal(bytes.readUInt16BE(), call ? 0x4eb9 : 0x4ef9, patch.what);
    assert.equal(bytes.readUInt32BE(2), target, patch.what);
    for (let i = 6; i < bytes.length; i += 2) assert.equal(bytes.readUInt16BE(i), 0x4e71, patch.what);
  } else {
    // The SHARC boot stream stores each 16-bit part little endian.
    assert.equal(patch.cpu, 'sharc');
    assert.equal(bytes.length, 6, patch.what);
    assert.equal(bytes.readUInt16LE(), call ? 0x1804 : 0x063e, patch.what);
    assert.equal(bytes.readUInt16LE(2) * 65536 + bytes.readUInt16LE(4), target, patch.what);
  }
}

function audit(plan, port, manifest, includeWrites) {
  const owner = manifest.module.id + '@' + manifest.module.version;
  one(plan.modules, (m) => m === owner, owner);
  const patches = plan.writes.filter(
    (w) => w.owner === owner && w.kind === 'patch' && (includeWrites || /^(hook|retarget) /.test(w.what)),
  );
  const hooks = plan.hooks.filter((h) => h.module === owner);
  const seen = new Set();
  const rows = [];
  const applies = (op) => !op.devices || op.devices.includes(plan.base.device);
  for (const op of manifest.op.filter(applies)) {
    if (!includeWrites && op.op !== 'hook') continue;
    assert.ok(['hook', 'write'].includes(op.op), 'Unhandled operation ' + op.op);
    const spec = op.op === 'hook' ? one(port.hook, (h) => h.name === op.hook, op.hook) : null;
    const name = spec ? spec.site : op.anchor;
    const site = one(port.anchor, (a) => a.name === name, name);
    const resource = grouped.get(op.hook) ?? name;
    one(manifest.claim.filter(applies), (c) => c.resource === resource, 'claim for ' + name);
    const kind = spec?.mode === 'retarget' ? 'retarget' : op.op;
    const offset = spec?.offset ?? op.offset ?? 0;
    const what = kind + ' ' + name + '+' + offset;
    const patch = one(patches, (w) => w.what === what, what);
    assert.ok(!seen.has(patch), 'Duplicate ' + what);
    seen.add(patch);
    assert.equal(patch.cpu, site.cpu, what);
    assert.equal(patch.addr, site.addr + offset, what);
    assert.ok(offset >= 0 && patch.len > 0, what);
    const bytes = Buffer.from(patch.new_hex, 'hex');
    assert.equal(bytes.toString('hex'), patch.new_hex, what);
    assert.equal(createHash('sha256').update(bytes).digest('hex'), patch.new_sha256, what);
    const symbol = op.to ?? op.value;
    const target = plan.symbols[owner + ':' + symbol];
    assert.ok(Number.isInteger(target), 'Missing target ' + symbol);
    if (kind === 'write') {
      // Data anchors can fingerprint only the start of a table. The exact
      // destination word has its own mandatory digest in the manifest.
      if (offset + patch.len > site.len) {
        const tables = readToml('../../../../ports/fw/samples.toml').data;
        const table = one(tables, (t) => t.name === name, 'data table ' + name);
        assert.ok(offset + patch.len <= table.rule.len, 'Outside ' + name);
      }
      assert.equal(patch.len, op.width, what);
      assert.ok(op.expect_sha256, 'Missing stock digest for ' + name);
      assert.equal(patch.old_sha256, op.expect_sha256, what);
      assert.equal(patch.cpu, 'cf', 'Only ColdFire pointer writes are supported');
      assert.equal(patch.new_hex, target.toString(16).padStart(2 * op.width, '0'), what);
    } else {
      assert.ok(offset + patch.len <= site.len, what);
      // A few sites cover only part of an anchor. Check their old bytes on the extracted MAIN.
      checkBranch(patch, bytes, target, kind === 'retarget');
      if (kind === 'retarget') assert.equal(patch.len, site.len, what);
      if (patch.len === site.len) assert.equal(patch.old_sha256, site.sha256, what);
      if (kind === 'hook') {
        const entry = one(hooks, (h) => h.hook === op.hook, op.hook);
        assert.equal(entry.anchor, name, what);
        assert.equal(entry.addr, patch.addr, what);
        assert.equal(entry.site_len, patch.len, what);
        assert.equal(entry.to, target, what);
        assert.equal(entry.cpu, site.cpu, what);
        assert.equal(entry.offset, offset, what);
        // SHARC short-word PCs use the alias in packages/patchkit/src/dsp.rs.
        const next = patch.addr + patch.len;
        assert.equal(entry.ret, site.cpu === 'cf' ? next : (next - 0x2800_0000) / 2, what);
        assert.equal(entry.displaced, spec.mode === 'replace' ? 'drop' : 'run', what);
        if (entry.displaced === 'run') {
          const suffix = offset ? '.' + offset : '';
          const tail = plan.symbols[owner + ':hook.' + name + suffix + '.tail'];
          assert.ok(Number.isInteger(tail) && tail > 0, what);
          assert.equal(entry.tail, tail, what);
        } else {
          assert.equal(entry.tail, null, what);
        }
      }
    }
    rows.push({ owner, kind, name, symbol, offset, bytes: patch.len, anchorBytes: site.len });
  }
  assert.equal(seen.size, patches.length, 'Unaccounted patches for ' + owner);
  assert.equal(rows.filter((r) => r.kind === 'hook').length, hooks.length, 'Unaccounted hooks for ' + owner);
  return rows;
}

const file = process.argv[2];
if (!file) throw new Error('Pass the runtime.plan.json from the candidate package');
const plan = JSON.parse(readFileSync(file, 'utf8'));
const id = plan.base.device + '-' + plan.base.version;
const adapters = ['live-samples', 'tool-view', 'input', 'ui', 'platform', 'sample-pool', 'health',
  'dsp-link', 'dsp-voice', 'fx', 'rows'].map((name) => readToml('../../' + name + '/module.toml'));
for (const m of adapters) assert.ok((m.module.ports ?? Object.keys(m.targets)).includes(id), 'Unsupported port ' + id);
const port = readToml('../../../../ports/' + id + '.toml');
assert.equal(plan.base.syx_sha256, port.port.syx_sha256, 'Stock base differs from port');
const sites = adapters.flatMap((m) => audit(plan, port, m, ['core/live-samples', 'core/tool-view'].includes(m.module.id)));
assert.equal(sites.filter((s) => s.kind === 'hook').length, plan.hooks.length, 'Unexpected hook owner');
const branches = plan.writes.filter((w) => w.kind === 'patch' && /^(hook|retarget) /.test(w.what));
assert.equal(sites.filter((s) => s.kind !== 'write').length, branches.length, 'Unexpected branch');
console.log(JSON.stringify({ base: plan.base, output: plan.output.syx_sha256, sites }, null, 2));
