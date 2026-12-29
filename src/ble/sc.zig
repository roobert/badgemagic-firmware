// WCH SMP uses least-significant octet first. Bluetooth Core Vol 3 Part H
// sections 2.2.6-2.2.9 specify CMAC messages in most-significant octet order.
const std = @import("std");
const P256 = std.crypto.ecc.P256;
const Cmac = std.crypto.auth.cmac.CmacAes128;
const Key = [16]u8;
const Field = [32]u8;
const Address = [6]u8;

fn reverse(bytes: anytype) @TypeOf(bytes) {
    var copy = bytes;
    std.mem.reverse(u8, &copy);
    return copy;
}

fn mac(key: Key, message: []const u8) Key {
    var tag: Key = undefined;
    Cmac.create(&tag, message, &key);
    return tag;
}

export fn sc_public(out: *[64]u8, secret: *const Field) c_int {
    P256.scalar.rejectNonCanonical(secret.*, .little) catch return -1;
    const point = P256.basePoint.mul(secret.*, .little) catch return -1;
    const p = point.affineCoordinates();
    out.* = p.x.toBytes(.little) ++ p.y.toBytes(.little);
    return 0;
}

export fn sc_shared(x: *const Field, y: *const Field, secret: *const Field, out: *Field) c_int {
    P256.scalar.rejectNonCanonical(secret.*, .little) catch return -1;
    const peer = P256.fromSerializedAffineCoordinates(x.*, y.*, .little) catch return -1;
    const point = peer.mul(secret.*, .little) catch return -1;
    out.* = point.affineCoordinates().x.toBytes(.little);
    return 0;
}

export fn sc_f4(u: *const Field, v: *const Field, x: *const Key, z: u8, out: *Key) c_int {
    const message = reverse(u.*) ++ reverse(v.*) ++ [1]u8{z};
    out.* = reverse(mac(reverse(x.*), &message));
    return 0;
}

export fn sc_g2(u: *const Field, v: *const Field, x: *const Key, y: *const Key, passkey: *u32) c_int {
    const message = reverse(u.*) ++ reverse(v.*) ++ reverse(y.*);
    const tag = mac(reverse(x.*), &message);
    passkey.* = std.mem.readInt(u32, tag[12..16], .big) % 1000000;
    return 0;
}

fn addresses(t1: u8, addr1: *const Address, t2: u8, addr2: *const Address) [14]u8 {
    return [1]u8{t1} ++ reverse(addr1.*) ++ [1]u8{t2} ++ reverse(addr2.*);
}

export fn sc_f5(w: *const Field, n1: *const Key, n2: *const Key, t1: u8, a1: *const Address, t2: u8, a2: *const Address, mackey: *Key, ltk: *Key) c_int {
    const salt = comptime le("6C888391AAF5A53860370BDB5A6083BE");
    const t = mac(reverse(salt), &reverse(w.*));
    var message = [1]u8{0} ++ "btle".* ++ reverse(n1.*) ++ reverse(n2.*) ++ addresses(t1, a1, t2, a2) ++ [2]u8{ 1, 0 };
    mackey.* = reverse(mac(t, &message));
    message[0] = 1;
    ltk.* = reverse(mac(t, &message));
    return 0;
}

export fn sc_f6(w: *const Key, n1: *const Key, n2: *const Key, r: *const Key, io: *const [3]u8, t1: u8, a1: *const Address, t2: u8, a2: *const Address, out: *Key) c_int {
    const message = reverse(n1.*) ++ reverse(n2.*) ++ reverse(r.*) ++ reverse(io.*) ++ addresses(t1, a1, t2, a2);
    out.* = reverse(mac(reverse(w.*), &message));
    return 0;
}

// A new OS-generated master seed is provisioned for each USB install.
// The boot sequence is committed to EEPROM before deriving any bytes.
export fn sc_derive(seed: *const Field, boot: u32, index: u32, out: *Field) void {
    var msg = "BadgeMagic-SC-v1".* ++ [_]u8{0} ** 8;
    std.mem.writeInt(u32, msg[16..20], boot, .little);
    std.mem.writeInt(u32, msg[20..24], index, .little);
    std.crypto.auth.hmac.sha2.HmacSha256.create(out, &msg, seed);
}

// Bluetooth Core Vol 3 Part H Appendix D.2-D.5, in wire order.
fn le(comptime hex: []const u8) [hex.len / 2]u8 {
    var bytes: [hex.len / 2]u8 = undefined;
    _ = std.fmt.hexToBytes(&bytes, hex) catch unreachable;
    return reverse(bytes);
}
test "Bluetooth LE SC known answers" {
    const expect = std.testing.expectEqual;
    const u = le("20b003d2f297be2c5e2c83a7e9f9a5b9eff49111acf4fddbcc0301480e359de6");
    const v = le("55188b3d32f6bb9a900afcfbeed4e72a59cb9ac2f19d7cfb6b4fdd49f47fc5fd");
    const w = le("ec0234a357c8ad05341010a60a397d9b99796b13b4f866f1868d34f373bfa698");
    const n1 = le("d5cb8454d177733effffb2ec712baeab");
    const n2 = le("a6e8e7cc25a75f6e216583f7ff3dc4cf");
    const r = le("12a3343bb453bb5408da42d20c2d0fc8");
    const a = le("56123737bfce");
    const b = le("a713702dcfc1");
    var out: Key = undefined;
    var mk: Key = undefined;
    var code: u32 = undefined;
    try expect(0, sc_f4(&u, &v, &n1, 0, &out));
    try expect(le("f2c916f107a9bd1cf1eda1bea974872d"), out);
    try expect(0, sc_f5(&w, &n1, &n2, 0, &a, 0, &b, &mk, &out));
    try expect(le("2965f176a1084a02fd3f6a20ce636e20"), mk);
    try expect(le("6986791169d7cd23980522b594750a38"), out);
    try expect(0, sc_f6(&mk, &n1, &n2, &r, &le("010102"), 0, &a, 0, &b, &out));
    try expect(le("e3c473989cd0e8c5d26c0b09da958f61"), out);
    try expect(0, sc_g2(&u, &v, &n1, &n2, &code));
    try expect(0x2f9ed5ba % 1000000, code);
}
test "P-256 public point, ECDH and rejection" {
    const expect = std.testing.expectEqual;
    const zero = [_]u8{0} ** 32;
    const one = [1]u8{1} ++ [_]u8{0} ** 31;
    const two = [1]u8{2} ++ [_]u8{0} ** 31;
    var p: [64]u8 = undefined;
    var out: Field = undefined;
    try expect(-1, sc_public(&p, &zero));
    try expect(0, sc_public(&p, &one));
    try expect(le("6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296"), p[0..32].*);
    try expect(0, sc_shared(p[0..32], p[32..64], &two, &out));
    try expect(le("7cf27b188d034f7e8a52380304b51ac3c08969e277f21b35a60b48fc47669978"), out);
    try expect(-1, sc_shared(&zero, &zero, &one, &out));
    try expect(-1, sc_shared(&one, &two, &one, &out));
}
