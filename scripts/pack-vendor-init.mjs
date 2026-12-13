// 直接更新未压缩的 EROFS 内联记录，保留原文件大小、标签及分区表。
import {execFileSync} from "node:child_process";
import {copyFileSync, constants, openSync, readSync, writeSync, closeSync, readFileSync} from "node:fs";
import assert from "node:assert/strict";

const [superImage, image, output, mode = "vendor"] = process.argv.slice(2);
assert(output && ["vendor", "odm"].includes(mode),
    "node scripts/pack-vendor-init.mjs <super.img> <分区镜像> <新 super.img> [vendor|odm]");
const dump = execFileSync("build/port-os4.0.6.0/tools/lpdump", [superImage], {encoding: "utf8"});
const part = dump.split("Name: " + mode + "_a\n")[1].split("----------------")[0];
const extent = part.match(/0 \.\. (\d+) linear super (\d+)/);
const start = Number(extent[2]) * 512;
const length = (Number(extent[1]) + 1) * 512;
const src = openSync(superImage, "r");
function read(pos, size) {
    const buf = Buffer.alloc(size);
    assert.equal(readSync(src, buf, 0, size, pos), size);
    return buf;
}

// liblp 给出展开后的扇区号，线刷包里是 Android sparse 的 RAW 块偏移。
const hdr = read(0, 28);
assert.equal(hdr.readUInt32LE(0), 0xed26ff3a);
assert.equal(hdr.readUInt32LE(24), 0);
const chunks = [];
let pos = hdr.readUInt16LE(8), logical = 0;
for (let i = 0; i < hdr.readUInt32LE(20); i++) {
    const chunk = read(pos, 12);
    const end = logical + chunk.readUInt32LE(4) * hdr.readUInt32LE(12);
    const type = chunk.readUInt16LE(0);
    assert.notEqual(type, 0xcac4);
    if (type === 0xcac1)
        chunks.push({logical, end, data: pos + hdr.readUInt16LE(10)});
    logical = end;
    pos += chunk.readUInt32LE(8);
}

const edits = [];
function replaceInit(path, action, comment) {
    const info = execFileSync("dump.erofs", ["-e", "--path=" + path, image], {encoding: "utf8"});
    const original = execFileSync("dump.erofs", ["--cat", "--path=" + path, image]);
    const row = info.match(/0:\s+0\.\.\s*\d+\s*\|\s*(\d+)\s*:\s*(\d+)\.\./);
    assert.equal(Number(row[1]), original.length);
    const offset = start + Number(row[2]);
    assert(offset + original.length <= start + length);
    const chunk = chunks.find(c => c.logical <= offset && offset + original.length <= c.end);
    const physical = chunk.data + offset - chunk.logical;
    let patched;
    if (mode === "odm") {
        const rc = readFileSync("src/mslg/mslgservice.rc");
        assert(rc.length <= original.length && original.includes("service mslgrootfs "));
        patched = Buffer.alloc(original.length, 10);
        rc.copy(patched);
    } else {
        patched = Buffer.from(original);
        const index = original.indexOf(action);
        assert(index >= 0 && comment.length < action.length);
        patched.write(comment.padEnd(action.length - 1) + "\n", index, "ascii");
    }
    const current = read(physical, original.length);
    if (current.equals(patched)) return;
    assert(current.equals(original), path);
    edits.push({physical, patched});
}

if (mode === "odm") {
    replaceInit("/etc/init/mslgservice.rc");
} else {
    // 原厂 vendor 没有 UFS 调试脚本，QSEECom 由启动镜像按驱动就绪顺序启动。
    replaceInit("/etc/init/hw/init.qti.ufs.rc",
        "on init\n    exec u:r:vendor-qti-testscripts:s0 -- /vendor/bin/sh /vendor/bin/init.qti.ufs.debug.sh\n",
        "# elish: vendor UFS test script absent");
    replaceInit("/etc/init/qseecomd.rc",
        "on init\n    wait /dev/qseecom\n    start vendor.qseecomd\n",
        "# elish: no legacy QSEECom transport");
}
closeSync(src);
copyFileSync(superImage, output, constants.COPYFILE_EXCL | constants.COPYFILE_FICLONE);
const dst = openSync(output, "r+");
for (const {physical, patched} of edits)
    assert.equal(writeSync(dst, patched, 0, patched.length, physical), patched.length);
closeSync(dst);
console.log(mode + "_a init records:", edits.length);
