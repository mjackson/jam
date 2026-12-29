const a = require("./c1.cjs");
exports.fromA = function () {
  return a.base + 5;
};
