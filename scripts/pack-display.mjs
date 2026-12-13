// 针对已经完成 OS 移植的线刷包更新启动镜像，保留该包各自的 Magisk 配置和 ODM。
import {readFileSync, writeFileSync, mkdirSync} from "node:fs";
import {
    components, extraFiles, readComponent, restoreBiometricHals, softwareFace,
    updateInit, useFpc, useMiTee,
} from "./packaging/ramdisk.mjs";
import {basename, join} from "node:path";
import {execFileSync} from "node:child_process";
import {gzipSync, gunzipSync} from "node:zlib";
import assert from "node:assert/strict";

const [base, output] = process.argv.slice(2);
assert(base && output, "node scripts/pack-display.mjs <base images> <staging images>");
mkdirSync(output, {recursive: true});
const align = (size, unit) => Math.ceil(size / unit) * unit;
const pad = (data, unit) => Buffer.concat([data], align(data.length, unit));
// 可逆引导的候选内核单独打包，正式 dist 保留已验证的版本。
const image = readFileSync(process.env.ELISH_KERNEL_IMAGE || "dist/Image");
const kernelRelease = image.toString("latin1").match(/Linux version (\S+) /)[1];

// 底包中没有的文件沿用 ashmem 的权限和设备号。
function appendFile(records, header, file, inode, data) {
    const name = Buffer.from("overlay.d/sbin/" + file + "\0");
    header.write(inode.toString(16).padStart(8, "0"), 6, 8, "ascii");
    header.write(data.length.toString(16).padStart(8, "0"), 54, 8, "ascii");
    header.write(name.length.toString(16).padStart(8, "0"), 94, 8, "ascii");
    records.push(pad(Buffer.concat([header, name]), 4), pad(data, 4));
}

// Android boot v3 使用 4 KiB 页，newc 内每个文件的名称和数据分别对齐到 4 字节。
function rebuildBoot(name) {
    const old = readFileSync(join(base, name));
    const header = Buffer.from(old.subarray(0, 4096));
    assert.equal(header.toString("ascii", 0, 8), "ANDROID!");
    assert.equal(header.readUInt32LE(40), 3);
    const start = 4096 + align(header.readUInt32LE(8), 4096);
    const cpio = gunzipSync(old.subarray(start, start + header.readUInt32LE(12)));
    const pending = new Map(components);
    const records = [];
    let moduleHeader;
    let nextInode = 1;
    let offset = 0;
    for (;;) {
        assert.equal(cpio.toString("ascii", offset, offset + 6), "070701");
        const inode = parseInt(cpio.toString("ascii", offset + 6, offset + 14), 16);
        nextInode = Math.max(nextInode, inode + 1);
        const size = parseInt(cpio.toString("ascii", offset + 54, offset + 62), 16);
        const len = parseInt(cpio.toString("ascii", offset + 94, offset + 102), 16);
        const file = cpio.toString("utf8", offset + 110, offset + 109 + len);
        const body = align(offset + 110 + len, 4);
        const next = align(body + size, 4);
        const key = basename(file);
        // 人脸试验镜像还改写了 VINTF，不能把它作为后续打包的普通 FPC 底包。
        assert(!file.startsWith("overlay.d/sbin/miface__"), "请使用未启用人脸试验的 FPC 底包");
        if (file === "overlay.d/sbin/adbd_elish" ||
            (useMiTee && file === "overlay.d/sbin/" + key && softwareFace.has(key))) {
            offset = next;
            continue;
        }
        if (file === "overlay.d/sbin/ashmem_linux.ko")
            moduleHeader = Buffer.from(cpio.subarray(offset, offset + 110));
        if (file === "TRAILER!!!") {
            for (const name of extraFiles) {
                if (!pending.has(name)) continue;
                appendFile(records, Buffer.from(moduleHeader), name, nextInode++, readComponent(name));
                pending.delete(name);
            }
        }
        const init = file === "overlay.d/init.elish618.rc";
        const fpManifest = useFpc && file === "overlay.d/sbin/vendor_manifest_618.xml";
        if (init || fpManifest || (file === "overlay.d/sbin/" + key && pending.has(key))) {
            const data = init ? updateInit(cpio.toString("utf8", body, body + size))
                : fpManifest ? restoreBiometricHals(cpio.toString("utf8", body, body + size))
                : readComponent(key);
            const entry = Buffer.from(cpio.subarray(offset, body));
            entry.write(data.length.toString(16).padStart(8, "0"), 54, 8, "ascii");
            records.push(entry, pad(data, 4));
            pending.delete(key);
        } else {
            records.push(cpio.subarray(offset, next));
        }
        offset = next;
        if (file === "TRAILER!!!") break;
    }
    assert.equal(pending.size, 0, [...pending.keys()].join(", "));
    assert(cpio.subarray(offset).every(b => !b));
    const ramdisk = gzipSync(pad(Buffer.concat(records), 512), {level: 6});
    header.writeUInt32LE(image.length, 8);
    header.writeUInt32LE(ramdisk.length, 12);
    const boot = Buffer.concat([header, pad(image, 4096), pad(ramdisk, 4096)]);
    writeFileSync(join(output, name), boot);
    console.log(name, kernelRelease, boot.length);
}

// 普通树与 ABL 树共用板级配置，分别按目标树的符号解析。
const boardOverlay = join(output, "..", "elish-board.dtbo");
const boardDtsi = ["hall", "audio", "gpu"].map(part =>
    readFileSync(`src/kernel/arch/arm64/boot/dts/qcom/sm8250-xiaomi-elish-${part}.dtsi`, "utf8"));
execFileSync("dtc", ["-@", "-I", "dts", "-O", "dtb", "-o", boardOverlay, "-"], {
    input: "/dts-v1/;\n/plugin/;\n" + boardDtsi.join("\n"),
});

// 沿用已匹配 ABL 的节点布局。phandle 属于各自的最终 DTB，不能从普通树照抄。
function rebuildVendorBoot(panel) {
    const name = "vendor_boot_" + panel + ".img";
    const old = readFileSync(join(base, name));
    assert.equal(old.toString("ascii", 0, 8), "VNDRBOOT");
    assert.equal(old.readUInt32LE(8), 3);
    const page = old.readUInt32LE(12);
    const pos = align(old.readUInt32LE(2096), page) + align(old.readUInt32LE(24), page);
    assert.equal(pos + align(old.readUInt32LE(2100), page), old.length);
    const dtb = join(output, "..", "sm8250-xiaomi-elish-" + panel + "-abl.dtb");
    writeFileSync(dtb, old.subarray(pos, pos + old.readUInt32LE(2100)));
    execFileSync("fdtoverlay", ["-i", dtb, "-o", dtb, boardOverlay]);
    const get = (type, node, key, tree = dtb) =>
        execFileSync("fdtget", ["-t", type, tree, node, key], {encoding: "utf8"}).trim();
    const touch = get("s", "/__symbols__", "touchscreen");
    const display = get("s", "/__symbols__", "display_panel");
    const handle = get("x", display, "phandle");
    // ABL 模板包含原厂保留内存布局，只同步 CSOT 板级设备树的 PM8009 状态。
    if (panel === "csot") {
        const board = "dist/dtbs/sm8250-xiaomi-elish-csot.dtb";
        // 普通树使用 /soc@0，ABL 树使用 /soc，按各自的符号解析父节点。
        for (const [parent, child] of [["spmi_bus", "pmic@a"], ["spmi_bus", "pmic@b"], ["apps_rsc", "regulators-2"]]) {
            const source = get("s", "/__symbols__", parent, board) + "/" + child;
            const node = get("s", "/__symbols__", parent) + "/" + child;
            const status = get("s", source, "status", board);
            execFileSync("fdtput", ["-t", "s", dtb, node, "status", status]);
        }
    }
    execFileSync("fdtput", ["-t", "x", dtb, touch, "panel", handle]);
    assert.equal(get("x", touch, "panel"), handle);
    // 与 wm_adsp 的 system_name 和 ASoC name_prefix 组合对应。
    for (const amp of ["trh","tlh","trl","tll","brh","blh","bll","brl"]) {
        const speaker = get("s", "/__symbols__", "spk_" + amp);
        assert.equal(get("s", speaker, "sound-name-prefix"), amp.toUpperCase());
        execFileSync("fdtput", ["-t", "s", dtb, speaker, "cirrus,subsystem-id", "elish"]);
    }
    const tree = readFileSync(dtb);
    const header = Buffer.from(old.subarray(0, pos));
    // 原机只在 panic 时请求热复位。普通重启强制走 RESET2 曾让 K81A 停在关机末尾。
    const cmdline = header.subarray(28, 28 + 2048);
    const args = cmdline.toString("ascii").split("\0", 1)[0].split(" ");
    cmdline.fill(0);
    cmdline.write(args.filter(arg => arg !== "reboot=warm").join(" "), "ascii");
    header.writeUInt32LE(tree.length, 2100);
    const vendor = Buffer.concat([header, pad(tree, page)]);
    writeFileSync(join(output, name), vendor);
    if (panel === "csot") writeFileSync(join(output, "vendor_boot.img"), vendor);
    console.log(name, "touch ->", display, handle);
}

rebuildBoot("boot.img");
if (useMiTee) process.exit(0);
rebuildBoot("boot_noroot.img");
for (const panel of ["csot", "boe"]) rebuildVendorBoot(panel);
