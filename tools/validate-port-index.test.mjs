import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import test from "node:test";

import { validatePortIndex } from "./validate-port-index.mjs";

const SAMPLE_SHA_A = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
const SAMPLE_SHA_B = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

function writeJson(filePath, data) {
  fs.mkdirSync(path.dirname(filePath), { recursive: true });
  fs.writeFileSync(filePath, JSON.stringify(data, null, 2), "utf8");
}

function createValidFixture(t) {
  const rootDir = fs.mkdtempSync(path.join(os.tmpdir(), "port-index-fixture-"));
  t.after(() => {
    fs.rmSync(rootDir, { recursive: true, force: true });
  });

  const upstream = {
    schema_version: 1,
    generated: "2026-12-17",
    count: 2,
    repositories: [
      {
        category: "tier1-ready",
        name: "alpha-port",
        path: "tier1-ready/alpha-port",
        upstream_repo: "example/alpha-port",
        upstream_url: "https://github.com/example/alpha-port",
        pinned_sha: SAMPLE_SHA_A,
      },
      {
        category: "tier2-coop",
        name: "beta-coop",
        path: "tier2-coop/beta-coop",
        upstream_repo: "example/beta-coop",
        upstream_url: "https://github.com/example/beta-coop",
        pinned_sha: SAMPLE_SHA_B,
      },
    ],
  };

  const index = {
    schema_version: 1,
    generated: "2026-12-17",
    count: 2,
    ports: [
      {
        slug: "alpha-port",
        category: "tier1-ready",
        path: "tier1-ready/alpha-port",
        upstream_repo: "example/alpha-port",
        pinned_sha: SAMPLE_SHA_A,
        build_system: "cmake",
        language: "C++",
        target_game: "Alpha Sample (Switch)",
        coop_capable: true,
        requires_update_version: "base-v1.0.0",
        license_file: "LICENSE",
        build_entrypoint: "cmake -B build && cmake --build build",
      },
      {
        slug: "beta-coop",
        category: "tier2-coop",
        path: "tier2-coop/beta-coop",
        upstream_repo: "example/beta-coop",
        pinned_sha: SAMPLE_SHA_B,
        build_system: "cargo",
        language: "Rust",
        target_game: "Beta Sample (PC)",
        coop_capable: true,
        requires_update_version: "native-pc-store",
        license_file: "LICENSE.md",
        build_entrypoint: "cargo build --release",
      },
    ],
  };

  writeJson(path.join(rootDir, "docs/UPSTREAM.json"), upstream);
  writeJson(path.join(rootDir, "tools/port-index.json"), index);

  fs.mkdirSync(path.join(rootDir, "tier1-ready/alpha-port"), { recursive: true });
  fs.writeFileSync(
    path.join(rootDir, "tier1-ready/alpha-port/LICENSE"),
    "MIT License\n",
    "utf8"
  );

  fs.mkdirSync(path.join(rootDir, "tier2-coop/beta-coop"), { recursive: true });
  fs.writeFileSync(
    path.join(rootDir, "tier2-coop/beta-coop/LICENSE.md"),
    "Apache-2.0 License\n",
    "utf8"
  );

  // Top-level .git directory is allowed and must be ignored.
  fs.mkdirSync(path.join(rootDir, ".git"), { recursive: true });

  return rootDir;
}

test("valid synthetic monorepo index passes", (t) => {
  const rootDir = createValidFixture(t);
  const res = validatePortIndex({ rootDir });
  assert.equal(res.ok, true);
  assert.equal(res.checkedCount, 2);
  assert.deepEqual(res.errors, []);
});

test("real monorepo port-index.json validates cleanly", () => {
  const res = validatePortIndex();
  assert.equal(res.ok, true, JSON.stringify(res.errors, null, 2));
  assert.equal(res.checkedCount, 26);
  assert.equal(res.stats.upstreamCount, 26);
  assert.equal(res.stats.indexCount, 26);
});

test("missing port directory fails validation", (t) => {
  const rootDir = createValidFixture(t);
  fs.rmSync(path.join(rootDir, "tier2-coop/beta-coop"), { recursive: true, force: true });

  const res = validatePortIndex({ rootDir });
  assert.equal(res.ok, false);
  assert.ok(
    res.errors.some((e) => e.code === "MISSING_PORT_DIR" && e.path === "tier2-coop/beta-coop"),
    `Expected MISSING_PORT_DIR, got: ${JSON.stringify(res.errors)}`
  );
});

test("missing license file fails validation", (t) => {
  const rootDir = createValidFixture(t);
  fs.rmSync(path.join(rootDir, "tier1-ready/alpha-port/LICENSE"));

  const res = validatePortIndex({ rootDir });
  assert.equal(res.ok, false);
  assert.ok(
    res.errors.some((e) => e.code === "MISSING_LICENSE_FILE"),
    `Expected MISSING_LICENSE_FILE, got: ${JSON.stringify(res.errors)}`
  );
});

test("nested .git directory inside a port fails validation", (t) => {
  const rootDir = createValidFixture(t);
  fs.mkdirSync(path.join(rootDir, "tier1-ready/alpha-port/.git"), { recursive: true });

  const res = validatePortIndex({ rootDir });
  assert.equal(res.ok, false);
  assert.ok(
    res.errors.some((e) => e.code === "NESTED_GIT" && e.path === "tier1-ready/alpha-port/.git"),
    `Expected NESTED_GIT, got: ${JSON.stringify(res.errors)}`
  );
});

test("leaked ROM extensions and console key files fail validation", (t) => {
  const badNames = [
    "tier1-ready/alpha-port/game.nsp",
    "tier1-ready/alpha-port/cart.xci",
    "tier2-coop/beta-coop/compressed.nsz",
    "tier2-coop/beta-coop/dump.xcz",
    "docs/prod.keys",
  ];

  for (const rel of badNames) {
    const rootDir = createValidFixture(t);
    const full = path.join(rootDir, rel);
    fs.mkdirSync(path.dirname(full), { recursive: true });
    fs.writeFileSync(full, "dummy", "utf8");

    const res = validatePortIndex({ rootDir });
    assert.equal(res.ok, false, `Expected failure for ${rel}`);
    assert.ok(
      res.errors.some((e) => e.code === "FORBIDDEN_ROM_OR_KEY" && e.path === rel),
      `Expected FORBIDDEN_ROM_OR_KEY for ${rel}, got: ${JSON.stringify(res.errors)}`
    );
  }
});

test("leaked private IP, email, or host path in docs/ or tools/ fails validation", (t) => {
  // Construct synthetic test strings dynamically so zero literals appear in source.
  const leaks = [
    { rel: "docs/notes.md", content: `host=${["100", "64", "1", "2"].join(".")}\n` },
    { rel: "docs/lan.md", content: `lan=${["192", "168", "0", "42"].join(".")}\n` },
    { rel: "tools/note.txt", content: `contact=${["private.user", "example.test"].join("@")}\n` },
    { rel: "tools/path.txt", content: `dir=${["", "Users", "sampleuser", "secrets"].join("/")}\n` },
  ];

  for (const leak of leaks) {
    const rootDir = createValidFixture(t);
    const full = path.join(rootDir, leak.rel);
    fs.mkdirSync(path.dirname(full), { recursive: true });
    fs.writeFileSync(full, leak.content, "utf8");

    const res = validatePortIndex({ rootDir });
    assert.equal(res.ok, false, `Expected privacy failure for ${leak.rel}`);
    assert.ok(
      res.errors.some((e) => e.code === "PRIVACY_LEAK" && e.path === leak.rel),
      `Expected PRIVACY_LEAK for ${leak.rel}, got: ${JSON.stringify(res.errors)}`
    );
  }
});

test("pinned_sha mismatch against docs/UPSTREAM.json fails validation", (t) => {
  const rootDir = createValidFixture(t);
  const indexPath = path.join(rootDir, "tools/port-index.json");
  const idx = JSON.parse(fs.readFileSync(indexPath, "utf8"));
  idx.ports[0].pinned_sha = "cccccccccccccccccccccccccccccccccccccccc";
  writeJson(indexPath, idx);

  const res = validatePortIndex({ rootDir });
  assert.equal(res.ok, false);
  assert.ok(
    res.errors.some((e) => e.code === "UPSTREAM_MISMATCH"),
    `Expected UPSTREAM_MISMATCH, got: ${JSON.stringify(res.errors)}`
  );
});
