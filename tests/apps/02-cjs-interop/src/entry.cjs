const c1 = require("./c1.cjs");
module.exports = function (flag) {
  if (flag) {
    const esm = require("./esm-target.js");
    return `${esm.esmLabel}:${esm.esmMul(c1.compute())}`;
  }
  return `off:${c1.base}`;
};
