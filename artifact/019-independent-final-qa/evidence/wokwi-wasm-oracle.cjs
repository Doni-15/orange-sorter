// Exercise the actual distributed WASM with a minimal host for the published chip ABI.
const assert = require("node:assert/strict");
const fs = require("node:fs");

const bytes = fs.readFileSync(process.argv[2]);
const moduleWasm = new WebAssembly.Module(bytes);
const memory = new WebAssembly.Memory({ initial: 32 });
const memoryView = new DataView(memory.buffer);
const memoryBytes = new Uint8Array(memory.buffer);
const attributes = [];
const pins = [];
let timer;
let i2c;
let now = 0;

function readString(pointer) {
  const end = memoryBytes.indexOf(0, pointer);
  return Buffer.from(memoryBytes.subarray(pointer, end)).toString("utf8");
}

function fields(pointer, count) {
  return Array.from({ length: count }, (_, index) =>
    memoryView.getUint32(pointer + 4 * index, true));
}

const chip = new WebAssembly.Instance(moduleWasm, { env: {
  memory,
  attrInit(ptr, value) {
    return attributes.push({ name: readString(ptr), value }) - 1;
  },
  attrRead(id) { return attributes[id].value; },
  pinInit(ptr, mode) { return pins.push({ name: readString(ptr), mode }) - 1; },
  pinMode(id, mode) { pins[id].mode = mode; },
  timerInit(ptr) {
    const [context, callback] = fields(ptr, 2);
    timer = { context, callback, deadline: Infinity };
    return 0;
  },
  i2cInit(ptr) {
    const [context, address, scl, sda, connect, read, write] = fields(ptr, 7);
    i2c = { context, address, scl, sda, connect, read, write };
    return 0;
  },
  timerStart(id, us, repeat) {
    assert.equal(id, 0);
    assert.equal(repeat, 0);
    timer.deadline = now + 1000 * us;
  },
  timerStartNanos(id, ns, repeat) {
    assert.equal(id, 0);
    assert.equal(repeat, 0);
    timer.deadline = now + ns;
  },
  timerStop(id) {
    assert.equal(id, 0);
    timer.deadline = Infinity;
  },
  getSimNanos() { return now; },
} });
chip.exports.chipInit();
const callbacks = chip.exports.__indirect_function_table;
function advance(to) {
  let calls = 0;
  while (timer.deadline <= to) {
    assert.ok(++calls < 100, "timer must advance");
    now = timer.deadline;
    timer.deadline = Infinity;
    callbacks.get(timer.callback)(timer.context);
  }
  now = to;
}
function connect(address, read) {
  return callbacks.get(i2c.connect)(i2c.context, address, Number(read));
}
function write(...bytes) {
  assert.equal(connect(0x29, false), 1);
  return bytes.map(value => callbacks.get(i2c.write)(i2c.context, value));
}
function read(command, size) {
  assert.deepEqual(write(command), [1]);
  assert.equal(connect(0x29, true), 1);
  return Array.from({ length: size }, () => callbacks.get(i2c.read)(i2c.context));
}
function words(data) {
  return Array.from({ length: data.length / 2 }, (_, i) => data[2 * i] | (data[2 * i + 1] << 8));
}

assert.equal(i2c.address, 0x29);
assert.equal(connect(0x28, false), 0);
assert.deepEqual(read(0x92, 1), [0x44]);
assert.deepEqual(write(0x81, 0xEB), [1, 1]);
assert.deepEqual(write(0x8F, 0x01), [1, 1]);
assert.deepEqual(write(0x80, 0x03), [1, 1]);
advance(52_799_999);
assert.equal(read(0x93, 1)[0] & 1, 0);
advance(52_800_000);
assert.equal(read(0x93, 1)[0] & 1, 1);
assert.deepEqual(words(read(0xB4, 8)), [400, 210, 100, 35]);
assert.deepEqual(words(read(0x96, 2)), [210]);
attributes.find(value => value.name === "red").value = 65535;
advance(103_200_000);
assert.deepEqual(words(read(0xB4, 8)), [400, 21504, 100, 35]);
assert.equal(read(0x93, 1)[0] & 0x10, 0x10);
assert.deepEqual(write(0xE6), [1]);
assert.equal(read(0x93, 1)[0] & 0x10, 0);
write(0x80, 0x01);
assert.equal(read(0x93, 1)[0] & 1, 0);
assert.equal(timer.deadline, Infinity);
console.log("WASM ABI host PASS: wrong-address NACK, ID=0x44, first AVALID at 52.8ms, RGBC auto-increment and repeat-word, red clipping 21504, interrupt clear and disable cleanup.");
