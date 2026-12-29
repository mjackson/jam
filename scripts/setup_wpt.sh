#!/usr/bin/env bash
set -euo pipefail

# Fetches a minimal sparse checkout of upstream web-platform-tests (WPT)
# pinned to the verified commit into .cache/wpt/ for running WPT suites.

WPT_DIR=".cache/wpt"
WPT_REV="b9c850702a053dab89273929bccb65037bc7d3ba"
WPT_URL="https://github.com/web-platform-tests/wpt.git"

if [[ -f "${WPT_DIR}/resources/testharness.js" && -f "${WPT_DIR}/resources/webidl2/lib/webidl2.js" && -f "${WPT_DIR}/interfaces/webidl.idl" && -f "${WPT_DIR}/webidl/ecmascript-binding/es-exceptions/DOMException-constants.any.js" && -f "${WPT_DIR}/url/resources/toascii.json" && -f "${WPT_DIR}/fetch/data-urls/resources/base64.json" && -f "${WPT_DIR}/WebCryptoAPI/getRandomValues.any.js" && -f "${WPT_DIR}/html/webappapis/structured-clone/structured-clone-battery-of-tests.js" && -f "${WPT_DIR}/dom/abort/timeout.any.js" ]]; then
    cur_rev="$(git -C "${WPT_DIR}" rev-parse HEAD 2>/dev/null || true)"
    if [[ "${cur_rev}" == "${WPT_REV}" ]]; then
        echo "setup-wpt: already at pinned revision ${WPT_REV}"
        exit 0
    fi
fi

rm -rf "${WPT_DIR}"
mkdir -p .cache
git init -q "${WPT_DIR}"
git -C "${WPT_DIR}" remote add origin "${WPT_URL}"
git -C "${WPT_DIR}" config core.sparseCheckout true
git -C "${WPT_DIR}" sparse-checkout set --cone \
    resources \
    common \
    console \
    dom/abort \
    dom/events \
    encoding \
    fetch/data-urls/resources \
    html/webappapis/atob \
    html/webappapis/microtask-queuing \
    html/webappapis/structured-clone \
    html/webappapis/timers \
    interfaces \
    url \
    WebCryptoAPI \
    webidl
git -C "${WPT_DIR}" fetch -q --depth=1 --filter=blob:none origin "${WPT_REV}"
git -C "${WPT_DIR}" checkout -q FETCH_HEAD
echo "setup-wpt: checked out pinned WPT revision ${WPT_REV}"
