#!/usr/bin/env node
/**
 * Paired red-then-green tester (clauses W-4 / V-3) for validate-port-index.test.mjs.
 *
 * 1. Swaps tools/validate-port-index.mjs with a deliberately broken stub that
 *    always reports ok: true.
 * 2. Runs node --test tools/validate-port-index.test.mjs and asserts it FAILS.
 * 3. Restores the exact original tools/validate-port-index.mjs in a finally block.
 * 4. Re-runs node --test tools/validate-port-index.test.mjs and asserts it PASSES.
 */

import { spawnSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const TOOLS_DIR = path.dirname(fileURLToPath(import.meta.url));
const VALIDATOR_PATH = path.join(TOOLS_DIR, "validate-port-index.mjs");
const TEST_PATH = path.join(TOOLS_DIR, "validate-port-index.test.mjs");

const BROKEN_VALIDATOR_STUB = `
export const DEFAULT_ROOT_DIR = ".";
export function validatePortIndex() {
  return {
    ok: true,
    checkedCount: 0,
    errors: [],
    stats: { upstreamCount: 0, indexCount: 0, scannedFiles: 0, privacyScannedFiles: 0 },
  };
}
export function runCli() {
  return 0;
}
`;

function runTestSuite() {
  return spawnSync(process.execPath, ["--test", TEST_PATH], {
    encoding: "utf8",
  });
}

function main() {
  const originalSource = fs.readFileSync(VALIDATOR_PATH, "utf8");
  let brokenFailedAsExpected = false;

  try {
    fs.writeFileSync(VALIDATOR_PATH, BROKEN_VALIDATOR_STUB, "utf8");
    const brokenRun = runTestSuite();
    if (brokenRun.status === 0) {
      throw new Error(
        "Red phase failed: test suite unexpectedly passed against broken validator stub"
      );
    }
    brokenFailedAsExpected = true;
    process.stdout.write("broken: test failed as expected\n");
  } finally {
    fs.writeFileSync(VALIDATOR_PATH, originalSource, "utf8");
  }

  const restoredSource = fs.readFileSync(VALIDATOR_PATH, "utf8");
  if (restoredSource !== originalSource) {
    throw new Error("Restoration integrity check failed: validator content mismatch");
  }

  if (!brokenFailedAsExpected) {
    process.exitCode = 1;
    return;
  }

  const restoredRun = runTestSuite();
  if (restoredRun.status !== 0) {
    process.stderr.write("Green phase failed: test suite failed after restoring validator\n");
    if (restoredRun.stdout) process.stderr.write(restoredRun.stdout);
    if (restoredRun.stderr) process.stderr.write(restoredRun.stderr);
    process.exitCode = 1;
    return;
  }

  process.stdout.write("restored: test passed\n");
}

main();
