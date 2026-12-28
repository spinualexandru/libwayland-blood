# Moves the workspace to another version of Blood, and finds out if that takes
# any work: upgrade.sh [VERSION], from the top folder. Without a version it takes
# the latest release. `make upgrade` runs it.
#
# It changes files but commits nothing. The exit status is 0 if everything
# passes afterwards. After a failure the changes stay, to continue from there.
set -eu

blood=${BLOOD:-blood}
upstream=${UPSTREAM:-../libwayland}
releases=https://github.com/anomalyco/blood/releases
logs=build/upgrade

die() { echo "upgrade: $*" >&2; exit 1; }

# Says what went wrong in step $1, whose output is in the log $1.
failed() {
	echo "FAIL $1: see $logs/$1.log"
	grep -E '^FAIL|rejected|error:|\*\*\*' "$logs/$1.log" | awk '!seen[$0]++' | head -n 20 | sed 's/^/     /' || true
}

stop() {
	failed "$1"
	echo
	case $1 in toolchain|packages)
		echo "Could not get Blood $new and its packages, so nothing was tested."
		exit 1
	esac
	echo "Blood $new needs work by hand. The changes so far are still here."
	echo "  What changed in Blood: $releases/tag/v$new"
	# Until the migration is through, the workspace pins the old version.
	[ "$1" != migration ] ||
		echo "  Finish the migration:  BLOOD_TOOLCHAIN=$new $migrate"
	echo "  Test again:            make -j4 all examples desktop && make test"
	echo "  Undo the upgrade:      git restore ."
	exit 1
}

# Runs a command as step $1.
step() {
	name=$1
	shift
	"$@" > "$logs/$name.log" 2>&1 || stop "$name"
	echo "ok   $name"
}

old=$(sed -n 's/.*toolchain: "\([^"]*\)".*/\1/p' workspace.blood)
[ -n "$old" ] || die "workspace.blood pins no toolchain"

new=${1:-}
if [ -z "$new" ]; then
	# The address of the latest release redirects to the one with its version.
	new=$(curl -fsSL -o /dev/null -w '%{url_effective}' "$releases/latest") || die "cannot look up the latest release"
	new=${new##*/}
fi
new=${new#v}
echo "$new" | grep -Eqx '[0-9]+\.[0-9]+\.[0-9]+' || die "not a version: $new"

if [ "$new" = "$old" ]; then
	echo "The workspace is on Blood $old already."
	exit
fi
[ "$(printf '%s\n' "$old" "$new" | sort -V | head -n 1)" = "$old" ] || die "$new is older than $old"
[ -z "$(git status --porcelain)" ] || die "commit or stash your changes first"
[ -d "$upstream/tests" ] || die "the tests need an upstream checkout in $upstream; set UPSTREAM"

mkdir -p "$logs"
rm -f "$logs"/*.log
echo "Blood $old -> $new"

# The new compiler does the migration. The workspace still pins the old one, so
# the environment has to name it.
step toolchain "$blood" toolchain install "$new"
step packages env BLOOD_TOOLCHAIN="$new" "$blood" pkg update
sed -i "s/$(echo "$old" | sed 's/\./\\./g')/$new/g" README.md
migrate="$blood rewrite --from $old --to $new --apply --allow-dirty"
step migration env BLOOD_TOOLCHAIN="$new" $migrate
grep -qF "toolchain: \"$new\"" workspace.blood || {
	echo "The migration did not reach $new. Maybe a version in between has to come first." >> "$logs/migration.log"
	cat "$logs/migration.log"
	stop migration
}

# From here on, the pin chooses the compiler.
unset BLOOD_TOOLCHAIN
if ! make -k -j4 all examples desktop > "$logs/build.log" 2>&1; then
	# The check names the errors of all packages. The C tests would run old files.
	make -k check > "$logs/check.log" 2>&1 || failed check
	stop build
fi
echo "ok   build"

# After the build only the first of these runs Blood, so they can share the time.
make -k check > "$logs/check.log" 2>&1 &
check=$!
make -k -j2 test-port test-upstream UPSTREAM="$upstream" > "$logs/tests.log" 2>&1 &
tests=$!
bad=
wait $check && echo "ok   check" || bad=check
wait $tests && echo "ok   tests" || bad="${bad:+$bad }tests"
case $bad in
"check tests") failed check; stop tests ;;
?*) stop "$bad" ;;
esac

echo
git --no-pager diff --stat
echo
if grep -q '^notes' "$logs/migration.log"; then
	sed -n '/^notes/,$p' "$logs/migration.log"
	echo "Everything passes on Blood $new, but read these notes about code that may have to change."
elif [ -n "$(git status --porcelain -- . ':!workspace.blood' ':!package.lock' ':!README.md')" ]; then
	echo "Everything passes on Blood $new. The migration changed code: look through the diff."
else
	echo "Everything passes on Blood $new. No code had to change."
fi
