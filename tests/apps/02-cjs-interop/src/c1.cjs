exports.base = 10;
const b = require("./c2.cjs");
exports.compute = function () {
  return exports.base + b.fromA();
};
