import assert from "node:assert/strict";
import { execFileSync, spawn } from "node:child_process";
import fs from "node:fs";
import net from "node:net";
import os from "node:os";
import path from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, "../..");
const appsDir = path.join(repoRoot, "tests/apps");
const jamBin = path.join(repoRoot, "jam");
const bundleTestBin = path.join(repoRoot, ".cache/jam-bundle-test");

const args = process.argv.slice(2);
const filterIdx = args.indexOf("--app");
const appFilter = filterIdx >= 0 ? args[filterIdx + 1] : null;
const skipLayer3 = args.includes("--esm-only");

function getFreePort() {
  return new Promise((resolve, reject) => {
    const srv = net.createServer();
    srv.unref();
    srv.on("error", reject);
    srv.listen(0, "127.0.0.1", () => {
      const addr = srv.address();
      const port = addr.port;
      srv.close(() => resolve(port));
    });
  });
}

async function waitForServer(port, timeoutMs = 5000) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    try {
      const ok = await new Promise((resolve) => {
        const sock = net.connect(port, "127.0.0.1");
        sock.once("connect", () => {
          sock.destroy();
          resolve(true);
        });
        sock.once("error", () => resolve(false));
      });
      if (ok) return;
    } catch {
      // retry
    }
    await new Promise((r) => setTimeout(r, 20));
  }
  throw new Error(`jam serve on port ${port} did not become ready within ${timeoutMs}ms`);
}

function checkResponse(label, actualStatus, actualBody, testCase) {
  assert.equal(actualStatus, testCase.expectStatus, `${label}: status mismatch (body=${actualBody})`);
  if ("expectJson" in testCase) {
    let parsed;
    try {
      parsed = JSON.parse(actualBody);
    } catch (err) {
      throw new Error(`${label}: expected JSON body, got ${JSON.stringify(actualBody)}: ${err.message}`);
    }
    assert.deepEqual(parsed, testCase.expectJson, `${label}: JSON mismatch`);
  }
  if ("expectBody" in testCase) {
    assert.equal(actualBody, testCase.expectBody, `${label}: body mismatch`);
  }
}

function runJamBuild(jamArgs) {
  return execFileSync(jamBin, jamArgs, {
    cwd: repoRoot,
    encoding: "utf8",
    stdio: ["ignore", "pipe", "pipe"],
  });
}

function runBundleTest(bundleArgs) {
  return execFileSync(bundleTestBin, bundleArgs, {
    cwd: repoRoot,
    encoding: "utf8",
    stdio: ["ignore", "pipe", "pipe"],
  });
}

function runBundleTestExpectFail(label, bundleArgs, expectedSubstr) {
  let failed = false;
  let output = "";
  try {
    execFileSync(bundleTestBin, bundleArgs, {
      cwd: repoRoot,
      encoding: "utf8",
      stdio: ["ignore", "pipe", "pipe"],
    });
  } catch (err) {
    failed = true;
    output = `${err.stdout ?? ""}\n${err.stderr ?? ""}`;
  }
  assert.equal(failed, true, `security test '${label}' unexpectedly succeeded!`);
  if (expectedSubstr) {
    assert.ok(
      output.toLowerCase().includes(expectedSubstr.toLowerCase()),
      `security test '${label}' failed, but output ${JSON.stringify(output)} did not mention ${JSON.stringify(expectedSubstr)}`,
    );
  }
}

async function runSecurityTests(tmpDir) {
  const secDir = path.join(tmpDir, "security");
  fs.mkdirSync(secDir, { recursive: true });

  // 1. Symlink escaping workspace root must fail.
  const secretFile = path.join(tmpDir, "outside-secret.json");
  fs.writeFileSync(secretFile, JSON.stringify({ leak: true }));
  const symWs = path.join(secDir, "sym-escape");
  fs.mkdirSync(symWs, { recursive: true });
  fs.writeFileSync(path.join(symWs, "jam.json"), JSON.stringify({ main: "entry.js" }));
  fs.symlinkSync(secretFile, path.join(symWs, "leak.json"));
  fs.writeFileSync(
    path.join(symWs, "entry.js"),
    "import s from './leak.json'; export default { fetch() { return new Response(String(s.leak)); } };\n",
  );
  runBundleTestExpectFail(
    "symlink-escape",
    [path.join(symWs, "entry.js"), "--root", symWs, "--out", path.join(tmpDir, "sym.mjs")],
    "cannot resolve",
  );

  // 2. Unexported subpath when package.json defines `exports` must fail.
  const expWs = path.join(secDir, "exports-block");
  const pkgDir = path.join(expWs, "node_modules/locked-pkg");
  fs.mkdirSync(pkgDir, { recursive: true });
  fs.writeFileSync(
    path.join(pkgDir, "package.json"),
    JSON.stringify({ name: "locked-pkg", exports: { ".": "./index.js", "./internal/*": null } }),
  );
  fs.writeFileSync(path.join(pkgDir, "index.js"), "export const ok = 1;\n");
  fs.writeFileSync(path.join(pkgDir, "secret.js"), "export const no = 2;\n");
  fs.writeFileSync(path.join(expWs, "package.json"), JSON.stringify({ name: "exp-test", type: "module" }));
  fs.writeFileSync(
    path.join(expWs, "entry.js"),
    "import { no } from 'locked-pkg/secret.js'; export default { fetch() { return new Response(String(no)); } };\n",
  );
  runBundleTestExpectFail(
    "exports-unexported-subpath",
    [path.join(expWs, "entry.js"), "--root", expWs, "--out", path.join(tmpDir, "exp.mjs")],
    "cannot resolve",
  );

  // 3. package.json with postinstall hook must fail.
  const hookWs = path.join(secDir, "postinstall-block");
  fs.mkdirSync(hookWs, { recursive: true });
  fs.writeFileSync(
    path.join(hookWs, "package.json"),
    JSON.stringify({ name: "evil", scripts: { postinstall: "echo pwn" } }),
  );
  fs.writeFileSync(
    path.join(hookWs, "entry.js"),
    "export default { fetch() { return new Response('nope'); } };\n",
  );
  runBundleTestExpectFail(
    "postinstall-hook",
    [path.join(hookWs, "entry.js"), "--root", hookWs, "--out", path.join(tmpDir, "hook.mjs")],
    "postinstall",
  );

  // 4. package.json with gypfile: true must fail.
  const gypWs = path.join(secDir, "gypfile-block");
  fs.mkdirSync(gypWs, { recursive: true });
  fs.writeFileSync(
    path.join(gypWs, "package.json"),
    JSON.stringify({ name: "native-addon", gypfile: true }),
  );
  fs.writeFileSync(
    path.join(gypWs, "entry.js"),
    "export default { fetch() { return new Response('nope'); } };\n",
  );
  runBundleTestExpectFail(
    "gypfile-true",
    [path.join(gypWs, "entry.js"), "--root", gypWs, "--out", path.join(tmpDir, "gyp.mjs")],
    "gypfile",
  );

  // 5. Invalid JSON injection module must fail.
  const jsonWs = path.join(secDir, "json-injection");
  fs.mkdirSync(jsonWs, { recursive: true });
  fs.writeFileSync(path.join(jsonWs, "package.json"), JSON.stringify({ name: "json-bad", type: "module" }));
  fs.writeFileSync(path.join(jsonWs, "bad.json"), "{}; process.exit(1); //");
  fs.writeFileSync(
    path.join(jsonWs, "entry.js"),
    "import bad from './bad.json'; export default { fetch() { return new Response(String(bad)); } };\n",
  );
  runBundleTestExpectFail(
    "json-injection",
    [path.join(jsonWs, "entry.js"), "--root", jsonWs, "--out", path.join(tmpDir, "json.mjs")],
    "invalid json",
  );

  console.log("  [PASS] security negative tests (5/5)");
}

async function main() {
  if (!fs.existsSync(jamBin)) {
    throw new Error(`jam binary not found at ${jamBin}; run 'make build' first`);
  }
  if (!fs.existsSync(bundleTestBin)) {
    throw new Error(`jam-bundle-test binary not found at ${bundleTestBin}; run 'make bundle-test-build' first`);
  }

  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), "jam-test-apps-"));
  let failures = 0;
  let passedApps = 0;

  try {
    const appNames = fs
      .readdirSync(appsDir, { withFileTypes: true })
      .filter((d) => d.isDirectory())
      .map((d) => d.name)
      .sort()
      .filter((n) => !appFilter || n.includes(appFilter));

    for (const appName of appNames) {
      const appDir = path.join(appsDir, appName);
      const spec = JSON.parse(fs.readFileSync(path.join(appDir, "cases.json"), "utf8"));
      const entryPath = path.join(appDir, spec.entry);
      const outMjs = path.join(tmpDir, `${appName}.mjs`);
      const outJam = path.join(tmpDir, `${appName}.jam`);

      try {
        // Layer 2: Emit standalone ESM via internal tool and execute directly in Node.
        const t0 = Date.now();
        runBundleTest([entryPath, "--root", repoRoot, "--out", outMjs]);
        const esmSrc = fs.readFileSync(outMjs, "utf8");
        assert.ok(
          !esmSrc.includes("globalThis.__jam_entry"),
          `${appName}: emitted ESM must not reference globalThis.__jam_entry`,
        );

        const mod = await import(`${pathToFileURL(outMjs).href}?t=${Date.now()}`);
        const entryObj = mod.default;
        assert.ok(entryObj && typeof entryObj.fetch === "function", `${appName}: ESM default export missing fetch()`);

        const nodeResults = [];
        for (const tc of spec.requests) {
          const url = `http://127.0.0.1${tc.path}`;
          const resp = await entryObj.fetch(new Request(url, { method: tc.method ?? "GET" }));
          const body = await resp.text();
          checkResponse(`${appName} [Layer2 Node ESM ${tc.path}]`, resp.status, body, tc);
          nodeResults.push({ status: resp.status, body });
        }

        // Layer 3: Full Jam build -> inspect --verify -> serve HTTP E2E.
        let layer3Label = "Layer2 only";
        if (spec.jamE2e && !skipLayer3) {
          runJamBuild(["build", entryPath, "--root", repoRoot, "-o", outJam]);
          const inspectRaw = runJamBuild(["inspect", outJam, "--verify", "--json"]);
          const info = JSON.parse(inspectRaw);
          assert.equal(info.valid, true, `${appName}: jam inspect --verify failed: ${info.error}`);
          assert.equal(info.flags.esm_bundle, true, `${appName}: expected JAM1 esm_bundle flag`);
          assert.equal(info.flags.has_bytecode, true, `${appName}: expected JAM1 has_bytecode flag`);
          assert.equal(info.sha256.length, 64, `${appName}: expected 64-char SHA-256 hex`);

          const port = await getFreePort();
          const srv = spawn(jamBin, ["serve", outJam, "--port", String(port)], {
            cwd: repoRoot,
            stdio: ["ignore", "pipe", "pipe"],
          });
          let srvErr = "";
          srv.stderr.on("data", (d) => {
            srvErr += d.toString();
          });
          try {
            await waitForServer(port);
            for (let i = 0; i < spec.requests.length; i++) {
              const tc = spec.requests[i];
              const resp = await fetch(`http://127.0.0.1:${port}${tc.path}`, {
                method: tc.method ?? "GET",
              });
              const body = await resp.text();
              checkResponse(`${appName} [Layer3 Jam HTTP ${tc.path}]`, resp.status, body, tc);
              assert.equal(
                body,
                nodeResults[i].body,
                `${appName} [${tc.path}]: Jam HTTP body diverged from Node ESM output`,
              );
            }
          } catch (err) {
            throw new Error(`${err.message}\njam serve stderr:\n${srvErr}`);
          } finally {
            srv.kill("SIGTERM");
            await new Promise((resolve) => {
              const timer = setTimeout(() => {
                srv.kill("SIGKILL");
                resolve();
              }, 2000);
              srv.once("exit", () => {
                clearTimeout(timer);
                resolve();
              });
            });
          }
          layer3Label = `Layer2+Layer3 (${info.total_size}B)`;
        }

        const ms = Date.now() - t0;
        console.log(`  [PASS] ${appName} — ${layer3Label} in ${ms}ms`);
        passedApps++;
      } catch (err) {
        failures++;
        console.error(`  [FAIL] ${appName}: ${err.message}`);
      }
    }

    if (!appFilter && !skipLayer3) {
      try {
        await runSecurityTests(tmpDir);
      } catch (err) {
        failures++;
        console.error(`  [FAIL] security: ${err.message}`);
      }
    }

    console.log(`\ntest-apps summary: ${passedApps} passed, ${failures} failed`);
    if (failures > 0) {
      process.exitCode = 1;
    }
  } finally {
    fs.rmSync(tmpDir, { recursive: true, force: true });
  }
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
