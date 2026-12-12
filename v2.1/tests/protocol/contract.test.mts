import assert from "node:assert/strict";
import { issuePhone } from "./issue-phone.mts";
import { createHash, X509Certificate } from "node:crypto";
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { test } from "node:test";

const fixtures = resolve(import.meta.dirname, "../../protocol/fixtures");
const fixture = (name: string) => readFileSync(join(fixtures, name), "utf8").trim();
const wire = JSON.parse(fixture("wire.json"));
const sha = (value: Buffer) => createHash("sha256").update(value).digest("hex");

test("public key fingerprints and QR bind the exact v3 fixture inputs", () => {
  assert.equal(sha(Buffer.from(fixture("gate-public.spki.b64"), "base64")), fixture("gate-pin.hex"));
  assert.equal(wire.gateId, fixture("gate-pin.hex"));
  assert.notEqual(sha(Buffer.from(fixture("other-public.spki.b64"), "base64")), wire.gateId);
  const phone = new X509Certificate(Buffer.from(wire.phoneDer, "hex"));
  assert.equal(sha(phone.publicKey.export({type: "spki", format: "der"})), wire.phoneId);
  assert.equal(wire.requestQR, "D5V2." + Buffer.from(wire.gateId + wire.phoneDer, "hex").toString("base64url"));
});

test("shared frames retain lengths, v3 opcodes, request IDs and capability flags", () => {
  const actions = ["status", "list", "grant", "revoke", "ped", "disable", "enable", "legacyOn", "legacyOff"];
  const codes = [1, 2, 3, 4, 5, 6, 6, 7, 7];
  for (const [i, action] of actions.entries()) {
    const request = Buffer.from(wire[action + "Request"], "hex");
    const response = Buffer.from(wire[action + "Response"], "hex");
    for (const frame of [request, response]) {
      assert.equal(frame.readUInt16BE(0), frame.length - 2);
      assert.equal(frame[2], 3);
      assert.equal(frame[3], codes[i]);
      assert.equal(frame.subarray(4, 20).toString("hex"), wire.requestId);
    }
    assert.equal(request.subarray(24, 56).toString("hex"), wire.gateId);
    assert.equal(response[26], action === "legacyOn" ? 3 : action === "legacyOff" ? 2 : 0);
  }
});

test("the Apple issuer signs a single P-256 certificate with the supplied key", {skip: process.platform !== "darwin"}, () => {
  const dir = mkdtempSync(join(tmpdir(), "newhaven-issuer-"));
  try {
    issuePhone(dir);
  } finally {
    rmSync(dir, {recursive: true, force: true});
  }
});
