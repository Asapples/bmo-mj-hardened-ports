#!/usr/bin/env node
/**
 * Deep validation module for the hardened ports monorepo.
 *
 * External seam: `validatePortIndex(options)` and `runCli(argv, io)`.
 * All cross-manifest parity checks, filesystem integrity walks, ROM/key bans,
 * and public-repo privacy scans live behind this single interface so callers
 * and tests share one surface with high leverage and locality.
 */

import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const MODULE_DIR = path.dirname(fileURLToPath(import.meta.url));
export const DEFAULT_ROOT_DIR = path.resolve(MODULE_DIR, "..");

const REQUIRED_STRING_FIELDS = [
  "slug",
  "category",
  "path",
  "upstream_repo",
  "pinned_sha",
  "build_system",
  "language",
  "target_game",
  "requires_update_version",
  "build_entrypoint",
];

const SHA_HEX_RE = /^[0-9a-f]{40}$/;

const FORBIDDEN_ROM_EXTENSIONS = new Set([".nsp", ".xci", ".nsz", ".xcz"]);
const FORBIDDEN_KEY_BASENAMES = new Set(["prod.keys", "title.keys"]);

// Generic RFC-based privacy rules: zero personal literals are stored in source.
// - RFC 6598 CGNAT/Tailscale IPv4 block
// - RFC 1918 local LAN IPv4 block
// - Workstation user home paths
// - Email addresses in authored root docs/ and tools/
const ALWAYS_BLOCKED_PATTERNS = [
  {
    name: "private-ip-rfc6598",
    regex: /\b100\.(?:6[4-9]|[7-9]\d|1[01]\d|12[0-7])\./g,
  },
  {
    name: "private-ip-rfc1918",
    regex: /\b192\.168\.\d{1,3}\./g,
  },
  {
    name: "private-host-path",
    regex: /(?:\/Users\/|C:\\Users\\)[A-Za-z0-9._-]+/g,
  },
];

const AUTHORED_DOC_EMAIL_PATTERN = {
  name: "email-address",
  regex: /\b[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}\b/g,
};

function toPosix(relPath) {
  return relPath.split(path.sep).join("/");
}

function isInsideDir(parentDir, candidatePath) {
  const resolvedParent = path.resolve(parentDir);
  const resolvedCandidate = path.resolve(candidatePath);
  return (
    resolvedCandidate === resolvedParent ||
    resolvedCandidate.startsWith(resolvedParent + path.sep)
  );
}

function readJsonFile(fullPath, relPath, errors, codePrefix) {
  if (!fs.existsSync(fullPath)) {
    errors.push({
      code: `${codePrefix}_MISSING`,
      path: relPath,
      message: `Required manifest file is missing: ${relPath}`,
    });
    return null;
  }
  try {
    return JSON.parse(fs.readFileSync(fullPath, "utf8"));
  } catch (err) {
    errors.push({
      code: `${codePrefix}_INVALID_JSON`,
      path: relPath,
      message: `Invalid JSON in ${relPath}: ${err.message}`,
    });
    return null;
  }
}

function validateEntrySchema(entry, idx, errors) {
  if (!entry || typeof entry !== "object" || Array.isArray(entry)) {
    errors.push({
      code: "INVALID_ENTRY",
      message: `Port entry at index ${idx} must be an object`,
    });
    return false;
  }

  const label = typeof entry.slug === "string" && entry.slug ? entry.slug : `#${idx}`;
  let valid = true;

  for (const field of REQUIRED_STRING_FIELDS) {
    if (typeof entry[field] !== "string" || entry[field].trim() === "") {
      errors.push({
        code: "INVALID_FIELD",
        path: entry.path || label,
        message: `Entry '${label}' is missing non-empty string field '${field}'`,
      });
      valid = false;
    }
  }

  if (typeof entry.coop_capable !== "boolean") {
    errors.push({
      code: "INVALID_FIELD",
      path: entry.path || label,
      message: `Entry '${label}' field 'coop_capable' must be a boolean`,
    });
    valid = false;
  }

  if (
    entry.license_file !== null &&
    (typeof entry.license_file !== "string" || entry.license_file.trim() === "")
  ) {
    errors.push({
      code: "INVALID_FIELD",
      path: entry.path || label,
      message: `Entry '${label}' field 'license_file' must be a non-empty string or null`,
    });
    valid = false;
  }

  if (typeof entry.pinned_sha === "string" && !SHA_HEX_RE.test(entry.pinned_sha)) {
    errors.push({
      code: "INVALID_SHA",
      path: entry.path || label,
      message: `Entry '${label}' has invalid 40-char hex pinned_sha '${entry.pinned_sha}'`,
    });
    valid = false;
  }

  return valid;
}

function validateParityAndFilesystem(rootDir, indexData, upstreamData, errors) {
  const ports = Array.isArray(indexData.ports) ? indexData.ports : null;
  const upstreamRepos = Array.isArray(upstreamData.repositories)
    ? upstreamData.repositories
    : null;

  if (!ports) {
    errors.push({
      code: "INDEX_SCHEMA_ERROR",
      message: "port-index.json must contain a 'ports' array",
    });
    return 0;
  }
  if (!upstreamRepos) {
    errors.push({
      code: "UPSTREAM_SCHEMA_ERROR",
      message: "UPSTREAM.json must contain a 'repositories' array",
    });
    return 0;
  }

  if (indexData.count !== ports.length) {
    errors.push({
      code: "COUNT_MISMATCH",
      message: `port-index.json count (${indexData.count}) does not match ports.length (${ports.length})`,
    });
  }
  if (upstreamData.count !== upstreamRepos.length) {
    errors.push({
      code: "UPSTREAM_COUNT_MISMATCH",
      message: `UPSTREAM.json count (${upstreamData.count}) does not match repositories.length (${upstreamRepos.length})`,
    });
  }

  const upstreamBySlug = new Map();
  for (const repo of upstreamRepos) {
    upstreamBySlug.set(repo.name, repo);
  }

  const seenSlugs = new Set();
  const seenPaths = new Set();

  ports.forEach((entry, idx) => {
    validateEntrySchema(entry, idx, errors);
    if (!entry || typeof entry !== "object") return;

    const { slug, path: entryPath } = entry;
    if (typeof slug === "string") {
      if (seenSlugs.has(slug)) {
        errors.push({
          code: "DUPLICATE_SLUG",
          path: entryPath,
          message: `Duplicate slug '${slug}' in port-index.json`,
        });
      }
      seenSlugs.add(slug);
    }

    if (typeof entryPath === "string") {
      if (seenPaths.has(entryPath)) {
        errors.push({
          code: "DUPLICATE_PATH",
          path: entryPath,
          message: `Duplicate path '${entryPath}' in port-index.json`,
        });
      }
      seenPaths.add(entryPath);
    }

    const upstream = upstreamBySlug.get(slug);
    if (!upstream) {
      errors.push({
        code: "EXTRA_INDEX_ENTRY",
        path: entryPath,
        message: `Entry '${slug}' in port-index.json is absent from docs/UPSTREAM.json`,
      });
    } else {
      for (const field of ["category", "path", "upstream_repo", "pinned_sha"]) {
        if (entry[field] !== upstream[field]) {
          errors.push({
            code: "UPSTREAM_MISMATCH",
            path: entryPath,
            message: `Entry '${slug}' field '${field}' ('${entry[field]}') does not match UPSTREAM.json ('${upstream[field]}')`,
          });
        }
      }
    }

    if (typeof entryPath === "string" && entryPath.length > 0) {
      const fullPortDir = path.resolve(rootDir, entryPath);
      if (!isInsideDir(rootDir, fullPortDir)) {
        errors.push({
          code: "PATH_TRAVERSAL",
          path: entryPath,
          message: `Entry '${slug}' path escapes monorepo root: ${entryPath}`,
        });
        return;
      }

      let stat;
      try {
        stat = fs.statSync(fullPortDir);
      } catch {
        stat = null;
      }

      if (!stat || !stat.isDirectory()) {
        errors.push({
          code: "MISSING_PORT_DIR",
          path: entryPath,
          message: `Port directory does not exist: ${entryPath}`,
        });
        return;
      }

      if (entry.license_file !== null && typeof entry.license_file === "string") {
        const licenseFull = path.resolve(fullPortDir, entry.license_file);
        if (!isInsideDir(fullPortDir, licenseFull)) {
          errors.push({
            code: "LICENSE_PATH_TRAVERSAL",
            path: `${entryPath}/${entry.license_file}`,
            message: `License path escapes port directory for '${slug}': ${entry.license_file}`,
          });
        } else {
          let licStat;
          try {
            licStat = fs.statSync(licenseFull);
          } catch {
            licStat = null;
          }
          if (!licStat || !licStat.isFile()) {
            errors.push({
              code: "MISSING_LICENSE_FILE",
              path: `${entryPath}/${entry.license_file}`,
              message: `Declared license_file does not exist: ${entryPath}/${entry.license_file}`,
            });
          }
        }
      }
    }
  });

  for (const repo of upstreamRepos) {
    if (!seenSlugs.has(repo.name)) {
      errors.push({
        code: "MISSING_INDEX_ENTRY",
        path: repo.path,
        message: `Repository '${repo.name}' from docs/UPSTREAM.json is missing from port-index.json`,
      });
    }
  }

  return ports.length;
}

function scanTreeForNestedGitAndRoms(rootDir, errors) {
  let scannedFiles = 0;

  function walk(currentDir, relPrefix) {
    let entries;
    try {
      entries = fs.readdirSync(currentDir, { withFileTypes: true });
    } catch (err) {
      errors.push({
        code: "FS_READ_ERROR",
        path: relPrefix || ".",
        message: `Failed reading directory '${relPrefix || "."}': ${err.message}`,
      });
      return;
    }

    for (const ent of entries) {
      const rel = relPrefix ? `${relPrefix}/${ent.name}` : ent.name;
      const full = path.join(currentDir, ent.name);

      if (ent.name === ".git") {
        if (relPrefix !== "") {
          errors.push({
            code: "NESTED_GIT",
            path: rel,
            message: `Nested .git entry found inside monorepo: ${rel}`,
          });
        }
        continue;
      }

      if (ent.isSymbolicLink()) {
        continue;
      }

      if (ent.isDirectory()) {
        walk(full, rel);
      } else if (ent.isFile()) {
        scannedFiles += 1;
        const lower = ent.name.toLowerCase();
        const ext = path.extname(lower);
        if (FORBIDDEN_KEY_BASENAMES.has(lower) || FORBIDDEN_ROM_EXTENSIONS.has(ext)) {
          errors.push({
            code: "FORBIDDEN_ROM_OR_KEY",
            path: rel,
            message: `Forbidden ROM or console key artifact found: ${rel}`,
          });
        }
      }
    }
  }

  walk(rootDir, "");
  return scannedFiles;
}

function scanPrivacySurface(rootDir, upstreamPortPaths, extraBlockedPatterns, errors) {
  let privacyScannedFiles = 0;
  const targets = ["docs", "tools"];

  function scanFile(fullPath, relPosix, checkEmails) {
    let buf;
    try {
      buf = fs.readFileSync(fullPath);
    } catch (err) {
      errors.push({
        code: "FS_READ_ERROR",
        path: relPosix,
        message: `Failed reading file '${relPosix}': ${err.message}`,
      });
      return;
    }
    // Skip binary files containing NUL bytes.
    if (buf.includes(0)) return;

    privacyScannedFiles += 1;
    const text = buf.toString("utf8");
    const patterns = [
      ...ALWAYS_BLOCKED_PATTERNS,
      ...(checkEmails ? [AUTHORED_DOC_EMAIL_PATTERN] : []),
      ...extraBlockedPatterns,
    ];

    for (const pattern of patterns) {
      const re = new RegExp(pattern.regex.source, pattern.regex.flags);
      const match = re.exec(text);
      if (match) {
        errors.push({
          code: "PRIVACY_LEAK",
          path: relPosix,
          message: `Blocked pattern '${pattern.name}' matched in ${relPosix}`,
        });
      }
    }
  }

  function walkScoped(dir, relPosix) {
    if (!fs.existsSync(dir)) return;
    const entries = fs.readdirSync(dir, { withFileTypes: true });
    for (const ent of entries) {
      if (ent.name === ".git") continue;
      const childRel = `${relPosix}/${ent.name}`;
      const childFull = path.join(dir, ent.name);

      // Exclude vendored upstream port trees located under tools/ (e.g., tools/nx-optimizer).
      if (ent.isDirectory() && upstreamPortPaths.has(childRel)) {
        continue;
      }

      if (ent.isSymbolicLink()) continue;

      if (ent.isDirectory()) {
        walkScoped(childFull, childRel);
      } else if (ent.isFile()) {
        // docs/audits/ stores immutable upstream git commit metadata with public author emails;
        // still scan it for private IPs and host paths, and scan all authored docs/tools for emails.
        const isImmutableAuditBundle = childRel.startsWith("docs/audits/");
        scanFile(childFull, childRel, !isImmutableAuditBundle);
      }
    }
  }

  for (const target of targets) {
    walkScoped(path.join(rootDir, target), target);
  }

  return privacyScannedFiles;
}

/**
 * Validate the monorepo port index against docs/UPSTREAM.json and the filesystem.
 *
 * @param {object} [options]
 * @param {string} [options.rootDir] Monorepo root directory.
 * @param {string} [options.indexRelPath] Relative path to port-index.json.
 * @param {string} [options.upstreamRelPath] Relative path to UPSTREAM.json.
 * @param {Array<{name: string, regex: RegExp}>} [options.extraBlockedPatterns] Additional privacy patterns.
 */
export function validatePortIndex(options = {}) {
  const rootDir = path.resolve(options.rootDir ?? DEFAULT_ROOT_DIR);
  const indexRelPath = options.indexRelPath ?? "tools/port-index.json";
  const upstreamRelPath = options.upstreamRelPath ?? "docs/UPSTREAM.json";
  const extraBlockedPatterns = options.extraBlockedPatterns ?? [];

  const errors = [];

  const indexData = readJsonFile(
    path.join(rootDir, indexRelPath),
    indexRelPath,
    errors,
    "INDEX"
  );
  const upstreamData = readJsonFile(
    path.join(rootDir, upstreamRelPath),
    upstreamRelPath,
    errors,
    "UPSTREAM"
  );

  let checkedCount = 0;
  const upstreamPortPaths = new Set();

  if (upstreamData && Array.isArray(upstreamData.repositories)) {
    for (const repo of upstreamData.repositories) {
      if (typeof repo.path === "string") {
        upstreamPortPaths.add(toPosix(repo.path));
      }
    }
  }

  if (indexData && upstreamData) {
    checkedCount = validateParityAndFilesystem(rootDir, indexData, upstreamData, errors);
  }

  const scannedFiles = scanTreeForNestedGitAndRoms(rootDir, errors);
  const privacyScannedFiles = scanPrivacySurface(
    rootDir,
    upstreamPortPaths,
    extraBlockedPatterns,
    errors
  );

  return {
    ok: errors.length === 0,
    checkedCount,
    errors,
    stats: {
      upstreamCount: upstreamData?.repositories?.length ?? 0,
      indexCount: indexData?.ports?.length ?? 0,
      scannedFiles,
      privacyScannedFiles,
    },
  };
}

export function runCli(argv = process.argv.slice(2), io = { stdout: process.stdout, stderr: process.stderr }) {
  let rootDir = DEFAULT_ROOT_DIR;
  let jsonOutput = false;

  for (let i = 0; i < argv.length; i += 1) {
    const arg = argv[i];
    if (arg === "--json") {
      jsonOutput = true;
    } else if (arg === "--root" && i + 1 < argv.length) {
      rootDir = path.resolve(argv[i + 1]);
      i += 1;
    } else if (arg === "--help" || arg === "-h") {
      io.stdout.write(
        "Usage: node tools/validate-port-index.mjs [--root <dir>] [--json]\n"
      );
      return 0;
    }
  }

  const result = validatePortIndex({ rootDir });

  if (jsonOutput) {
    io.stdout.write(`${JSON.stringify(result, null, 2)}\n`);
  } else if (result.ok) {
    io.stdout.write(
      `PASS: validated ${result.checkedCount} ports (${result.stats.scannedFiles} files scanned, ${result.stats.privacyScannedFiles} docs/tools files privacy-checked, 0 errors)\n`
    );
  } else {
    io.stderr.write(
      `FAIL: ${result.errors.length} validation error(s) across ${result.checkedCount} indexed ports:\n`
    );
    for (const err of result.errors) {
      const loc = err.path ? ` [${err.path}]` : "";
      io.stderr.write(`  - ${err.code}${loc}: ${err.message}\n`);
    }
  }

  return result.ok ? 0 : 1;
}

const isMain =
  typeof process.argv[1] === "string" &&
  fileURLToPath(import.meta.url) === path.resolve(process.argv[1]);

if (isMain) {
  process.exitCode = runCli();
}
