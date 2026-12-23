#!/bin/sh
# api.sh LIBDIR: checks that api.tsv has every function of the public headers,
# that each one is where it says, and that the libraries in LIBDIR export it.
set -eu

nm -D --defined-only "$1"/libwayland-*.so | awk '
function complain(what) { print "api.tsv: " what; failed = 1 }

FILENAME ~ /\.h$/ {
	if (match($0, /^wl_[a-z0-9_]*\(/)) {
		name = substr($0, 1, RLENGTH - 1)
		header = FILENAME
		sub(".*/", "", header)
		declared[header "\t" name] = 1
		if (previous ~ /^static inline/)
			entry["header", name] = 1
	}
	previous = $0
	next
}

FILENAME ~ /\.c$/ {
	if (match($0, /^wl_[a-z0-9_]*\(/))
		entry[FILENAME, substr($0, 1, RLENGTH - 1)] = 1
	next
}

FILENAME ~ /\.blood$/ {
	if ($1 == "namespace")
		space = $2
	if (match($0, /^@export\("[a-z0-9_]*"/))
		entry[FILENAME, substr($0, 10, RLENGTH - 10)] = 1
	if (match($0, /^(@inline\(always\) )?pub fn [A-Za-z0-9_.]*/)) {
		name = substr($0, 1, RLENGTH)
		sub(".*pub fn ", "", name)
		defined[FILENAME, space "." name] = 1
	}
	next
}

FILENAME != "api.tsv" {
	exported[$3] = 1
	next
}

FNR > 1 {
	split($0, column, "\t")
	name = column[2]
	key = column[1] "\t" name
	if (!(key in declared))
		complain(column[1] " does not declare " name)
	if (key in listed)
		complain(name " is there twice")
	listed[key] = 1
	if (column[3] != "-" && !((column[4], column[3]) in defined))
		complain(column[4] " does not define " column[3])
	if (!((column[5], name) in entry))
		complain(name " is not in " column[5])
	if (column[5] != "header" && !(name in exported))
		complain("no library exports " name)
}

END {
	for (key in declared)
		if (!(key in listed))
			complain("nothing about " key)
	exit failed
}' cabi/include/*.h cabi/native/*.c $(find src cabi -name '*.blood' ! -name '*_tests.blood') - api.tsv
