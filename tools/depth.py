#!/usr/bin/env python3
# Checks of the nesting limits of bto-c. Every form is compiled at the limit, one past it, and far
# past it. Forms at the limit must compile. Past it, compiling must fail with the error for that
# limit alone. --stack=KIB sets the stack size of every run. With --lsp=PATH, the language server
# opens every form and has to exit cleanly.
import json
import subprocess
import sys

FUNCTION = 'fn f(x: f32) -> f32 {\n\treturn %s;\n}\n'


STACK = 'stack overflow'
DEEP = 'this type is nested more than 64 levels deep'
NESTED = 'this is nested more than 1024 levels deep'
BODY = 'fn f(x: f32, c: b32) -> f32 {\n\t%s\n\treturn x;\n}\n'


def chain(n):
	return ' + '.join(['x'] * n)


def program(*parts):
	return '\n'.join(parts) + '\n'


def aliases(n):
	return program('type A0 = u32;', *['type A%d = [array; 1]A%d;' % (i + 1, i) for i in range(n)],
		'fn f() -> u32 { let x: A%d; return 0; }' % n)


# Write a chain of definitions, each made from the next one, and a use of the first.
def chained(line, last, use):
	return lambda n: program(*[line % (i, i + 1) for i in range(n)], last % n, use)


def instances(n, step):
	return program(*['fn g%d[T: Any](x: T) -> T { %s return x; }' % (i, step(i + 1)) for i in range(n)],
		'fn g%d[T: Any](x: T) -> T { return x; }' % n, 'fn main() -> u32 { return g0(1 as u32); }')


FORMS = {
	'sum': (1019, 30000, STACK, lambda n: FUNCTION % chain(n)),
	'right': (507, 30000, STACK, lambda n: FUNCTION % ('x + (%s) + %s' % (chain(n), chain(n)))),
	'cast': (1018, 30000, STACK, lambda n: FUNCTION % ('x' + ' as f32' * n)),
	'swizzle': (1017, 30000, STACK, lambda n:
		'fn f(v: f32x4) -> f32 {\n\treturn v%s.x;\n}\n' % ('.wzyx' * n)),
	'else': (1019, 30000, STACK, lambda n:
		'fn f(b: b32) {\n\t%s\n}\n' % ' else '.join(['if b {}'] * n)),
	'array': (63, 1000, DEEP, lambda n:
		'fn f() -> u32 {\n\tlet x: %su32;\n\treturn 0;\n}\n' % ('[array; 1]' * n)),
	'alias': (63, 30000, DEEP, aliases),
	'instance': (62, 30000, 'an instance nests this type more than 64 levels deep', lambda n:
		instances(n, lambda i: 'let y = g%d([array; 1]T { x });' % i)),
	'fan': (11, 64, 'generic functions are instantiated too many times here', lambda n:
		instances(n, lambda i: 'let a = g%d([array; 1]T { x }); let b = g%d([array; 2]T { x, x });' % (i, i))),
	'block': (509, 30000, STACK, lambda n: BODY % ('{ ' * n + 'x += 1.0;' + ' }' * n)),
	'if': (509, 30000, STACK, lambda n: BODY % ('if c { ' * n + 'x += 1.0;' + ' }' * n)),
	'const-if': (509, 30000, STACK, lambda n: BODY % ('const if true { ' * n + 'x += 1.0;' + ' }' * n)),
	'index': (203, 30000, STACK, lambda n:
		'fn f(a: [array; 4]u32) -> u32 {\n\treturn %s;\n}\n' % ('a[' * n + '0' + ' & 3]' * n)),
	'ternary': (1018, 30000, STACK, lambda n:
		'fn f(c: b32, x: f32) -> f32 {\n\treturn %s;\n}\n' % ('c ? x : ' * n + 'x')),
	'call': (254, 30000, STACK, lambda n:
		'fn g(x: f32) -> f32 { return x; }\n' + FUNCTION % ('g(' * n + 'x' + ')' * n)),
	'chained-const': (340, 30000, NESTED, chained('const C%d: u32 = C%d + 1;', 'const C%d: u32 = 1;',
		'fn f() -> u32 { return C0; }')),
	'chained-alias': (511, 30000, NESTED, chained('type T%d = T%d;', 'type T%d = u32;',
		'fn f() -> T0 { return 0; }')),
	'chained-struct': (61, 30000, (DEEP, NESTED), chained('struct S%d { a: S%d }',
		'struct S%d { a: u32 }', 'fn f(s: S0) -> u32 { return 0; }')),
}


def let_chain(n):
	lets = ''.join('\tlet x%d = x%d;\n' % (k, k - 1) for k in range(1, n + 1))
	return ('struct D {\n\t[[storage(0)]] out: [array; _]u32,\n\t[[storage(1)]] other: [array; _]u32,\n}\n'
		'fn pair(a: &storage [array; _]u32, b: &storage [array; _]u32) { a[0] = b[0]; }\n'
		'[[stage(.Compute), workgroup_size(1)]]\nfn main(cs: D) {\n\tlet x0 = &cs.out;\n%s'
		'\tpair(x%d, &cs.other);\n}\n' % (lets, n))


# Forms with no limit compile at any length on a 2 MiB stack.
CHAINS = {
	'let-chain': (60000, let_chain),
}


def limit(kib):
	def set():
		import resource
		resource.setrlimit(resource.RLIMIT_STACK, (kib << 10, resource.RLIM_INFINITY))
	return set if kib else None


def opened(path):
	uri = 'file://' + path
	frames = b''
	for message in (
		{'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {'capabilities': {}}},
		{'jsonrpc': '2.0', 'method': 'initialized', 'params': {}},
		{'jsonrpc': '2.0', 'method': 'textDocument/didOpen', 'params': {'textDocument':
			{'uri': uri, 'languageId': 'bento', 'version': 1, 'text': open(path).read()}}},
		{'jsonrpc': '2.0', 'id': 2, 'method': 'shutdown'},
		{'jsonrpc': '2.0', 'method': 'exit'}):
		body = json.dumps(message).encode()
		frames += b'Content-Length: %d\r\n\r\n' % len(body) + body
	return frames


def main(argv):
	options = dict(arg[2:].split('=', 1) for arg in argv[3:])
	compiler, scratch = argv[1], argv[2]
	stack = limit(int(options.get('stack', 0)))
	server = options.get('lsp')
	failed = False
	for name, (cap, far, message, make) in FORMS.items():
		messages = message if isinstance(message, tuple) else (message,)
		for n, status in ((cap, 0), (cap + 1, 1), (far, 1)):
			with open(scratch, 'w') as f:
				f.write(make(n))
			run = subprocess.run([compiler, '-o', '/dev/null', scratch],
				capture_output=True, text=True, preexec_fn=stack)
			lines = [line for line in run.stderr.split('\n') if line]
			good = run.returncode == status and (status == 0) == (not lines) \
				and all(line.endswith(tuple('error: ' + m for m in messages)) for line in lines)
			if not good:
				print(f'{name} of {n}: status {run.returncode}', lines[:1],
					file=sys.stderr)
				failed = True
			served = server and subprocess.run([server], input=opened(scratch),
				capture_output=True, preexec_fn=stack)
			if served and served.returncode != 0:
				print(f'{name} of {n}: bto-lsp status {served.returncode}', file=sys.stderr)
				failed = True
	for name, (n, make) in CHAINS.items():
		with open(scratch, 'w') as f:
			f.write(make(n))
		run = subprocess.run([compiler, '-o', '/dev/null', scratch], capture_output=True, text=True,
			preexec_fn=limit(2048))
		if run.returncode != 0 or run.stderr:
			print(f'{name} of {n}: status {run.returncode}', run.stderr.split('\n')[:1],
				file=sys.stderr)
			failed = True
	return 1 if failed else 0


if __name__ == '__main__':
	sys.exit(main(sys.argv))
