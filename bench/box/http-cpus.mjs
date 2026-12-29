import assert from 'node:assert/strict';

export function unique(list) {
  assert.equal(new Set(list).size, list.length, 'duplicate entries');
  return list;
}

function expand(mask) {
  return unique(mask.split(',').flatMap(part => {
    assert(/^\d+(-\d+)?$/.test(part), 'invalid CPU list');
    const [lo, hi = lo] = part.split('-').map(Number);
    assert(lo <= hi && hi < 65536, 'invalid CPU range');
    return Array.from({ length: hi - lo + 1 }, (_, i) => lo + i);
  }));
}

export function placement(topology, serverMask, clientMask) {
  const cores = new Map();
  for (const line of topology.split('\n')) {
    if (!line || line.startsWith('#')) continue;
    const [cpu, core, socket] = line.split(',');
    assert([cpu, core, socket].every(n => /^\d+$/.test(n)), 'missing Linux CPU topology');
    cores.set(Number(cpu), socket + ':' + core);
  }
  assert(cores.size && Boolean(serverMask) === Boolean(clientMask), 'set both CPU masks or neither');
  const ids = [...cores.keys()];
  const last = cores.get(ids.at(-1));
  const client = clientMask ? expand(clientMask) : ids.filter(i => cores.get(i) === last);
  const server = serverMask ? expand(serverMask) : ids.filter(i => cores.get(i) !== last);
  assert(server.length && [...server, ...client].every(i => cores.has(i)), 'need distinct online CPUs');
  const busy = new Set(client.map(i => cores.get(i)));
  assert(server.every(i => !busy.has(cores.get(i))), 'client and server share a physical core');
  return { server, client };
}

export function serverMask(server, threads) {
  assert(Number.isInteger(threads) && threads > 0 && threads <= server.length, 'invalid thread count');
  return threads === 1 ? String(server[0]) : server.join(',');
}
