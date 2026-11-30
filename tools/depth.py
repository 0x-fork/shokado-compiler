#!/usr/bin/env python3
# Checks of the nesting limits of bto-c. Every form is compiled at the limit, one past it, and far
# past it. Forms at the limit must compile. Past it, compiling must fail with the error for that
# limit alone.
import subprocess
import sys

FUNCTION = 'fn f(x: f32) -> f32 {\n\treturn %s;\n}\n'


STACK = 'stack overflow'
DEEP = 'this type is nested more than 64 levels deep'


def chain(n):
	return ' + '.join(['x'] * n)


def program(*parts):
	return '\n'.join(parts) + '\n'


def aliases(n):
	return program('type A0 = u32;', *['type A%d = [array; 1]A%d;' % (i + 1, i) for i in range(n)],
		'fn f() -> u32 { let x: A%d; return 0; }' % n)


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
}


def main(argv):
	compiler, scratch = argv[1], argv[2]
	failed = False
	for name, (cap, far, message, make) in FORMS.items():
		for n, status in ((cap, 0), (cap + 1, 1), (far, 1)):
			with open(scratch, 'w') as f:
				f.write(make(n))
			run = subprocess.run([compiler, '-o', '/dev/null', scratch],
				capture_output=True, text=True)
			lines = [line for line in run.stderr.split('\n') if line]
			good = run.returncode == status and (status == 0) == (not lines) \
				and all(line.endswith('error: ' + message) for line in lines)
			if not good:
				print(f'{name} of {n}: status {run.returncode}', lines[:1],
					file=sys.stderr)
				failed = True
	return 1 if failed else 0


if __name__ == '__main__':
	sys.exit(main(sys.argv))
