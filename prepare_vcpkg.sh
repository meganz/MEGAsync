#!/bin/bash
# Prepares a vcpkg checkout at the builtin-baseline of this repository's vcpkg.json.
#
# Each baseline gets its own folder, vcpkg_<first 8 characters of the commit>, created
# as a git worktree of a shared clone (vcpkg_git). A folder never moves to another
# commit, so the vcpkg tool, its helper scripts and the port versions are always the
# ones of that baseline, whatever other builds on the machine use. Nothing here is
# specific to one app: builds of different apps can share the same DIR.
#
# Folders not used for --keep-days days are removed. They are recreated on demand.
#
# Usage:
#   prepare_vcpkg.sh [--base DIR] [--keep-days N]   prepare, then print VCPKG_ROOT=,
#                                                   VCPKG_COMMIT=, VCPKG_DOWNLOADS= and
#                                                   VCPKG_LEASE=
#   prepare_vcpkg.sh [--base DIR] --clean-build-dirs [--lease TOKEN]
#                                                   give back the lease TOKEN and, when no
#                                                   other build holds the folder of the
#                                                   current baseline, remove its buildtrees
#                                                   and packages
#
# DIR defaults to the parent of the repository. Runs on the same DIR serialize on a
# lock taken by this script. That lock only covers the script itself. vcpkg waits on its
# own lock when another build is installing in the same folder, so overlapping builds
# are safe; a lock around the whole build (in Jenkins, vcpkg-<node name>) only makes
# that wait visible and keeps prepare, build and clean of one build together.
# A lease marks the folder as in use between the two invocations; leases older than a
# day are ignored, so a build that died without cleaning up does not block the cleanup
# forever.
set -e

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
base="$(dirname "$repo")"
keep_days=180
clean_build_dirs=0
lease=""
lock_wait_seconds=1800
lease_max_hours=24

while [ $# -gt 0 ]; do
    case "$1" in
        --base) base="$2"; shift 2 ;;
        --keep-days) keep_days="$2"; shift 2 ;;
        --clean-build-dirs) clean_build_dirs=1; shift ;;
        --lease) lease="$2"; shift 2 ;;
        *) echo "Unknown argument: $1" >&2; exit 2 ;;
    esac
done

if command -v cygpath > /dev/null; then
    # Jenkins runs this with System32 ahead of Git's tools in PATH, and the find there is
    # the Windows one, which takes none of the options used here.
    PATH="/usr/bin:$PATH"
    base="$(cygpath -u "$base")"
fi
mkdir -p "$base"
base="$(cd "$base" && pwd)"

log() { echo "[prepare_vcpkg] $*" >&2; }

native_path() {
    if command -v cygpath > /dev/null; then cygpath -w "$1"; else echo "$1"; fi
}

# mkdir is atomic on every platform we build on, so it serves as the lock. The owner
# file lets a later run discard a lock left by a process that is gone from this host.
lock_dir="$base/.prepare_vcpkg.lock"
lock_held=0

release_lock() {
    if [ "$lock_held" = 1 ]; then
        rm -rf "$lock_dir"
        lock_held=0
    fi
}

take_lock() {
    local waited=0
    local owner host pid claim
    while ! mkdir "$lock_dir" 2> /dev/null; do
        owner="$(cat "$lock_dir/owner" 2> /dev/null || true)"
        host="${owner% *}"
        pid="${owner#* }"
        if [ -n "$owner" ] && [ "$host" = "$(hostname)" ] && ! kill -0 "$pid" 2> /dev/null; then
            # Other waiters may have seen the same dead owner, and one may already have
            # discarded its lock and taken a new one. Renaming the owner file lets only one
            # waiter claim it, and its content tells whether it is still the dead owner's.
            claim="$lock_dir/owner.$$"
            if mv "$lock_dir/owner" "$claim" 2> /dev/null; then
                if [ "$(cat "$claim" 2> /dev/null)" = "$owner" ]; then
                    log "Discarding the lock left by process $pid, which is gone"
                    rm -rf "$lock_dir"
                    continue
                fi
                mv "$claim" "$lock_dir/owner" 2> /dev/null || true
            fi
        fi
        if [ "$waited" -ge "$lock_wait_seconds" ]; then
            log "Gave up waiting for $lock_dir, held by: ${owner:-unknown}"
            exit 1
        fi
        [ "$waited" = 0 ] && log "Waiting for $lock_dir, held by: ${owner:-unknown}"
        sleep 5
        waited=$((waited + 5))
    done
    lock_held=1
    echo "$(hostname) $$" > "$lock_dir/owner"
}

trap release_lock EXIT

commit="$(grep -o '"builtin-baseline"[^,}]*' "$repo/vcpkg.json" | grep -oE '[0-9a-f]{40}' || true)"
if [ -z "$commit" ]; then
    log "No builtin-baseline found in $repo/vcpkg.json"
    exit 1
fi

store="$base/vcpkg_git"
root="$base/vcpkg_${commit:0:8}"
downloads="$base/vcpkg_downloads"
stamp_name=".last-used"
leases_name=".leases"

# Prints the leases of $1 that are still valid, one per line. When they cannot be listed
# it prints a placeholder, so the folder counts as in use and nothing is removed.
live_leases() {
    [ -d "$1/$leases_name" ] || return 0
    find "$1/$leases_name" -type f -mmin "-$((lease_max_hours * 60))" 2> /dev/null || {
        log "Could not list the leases of $1; treating it as in use"
        echo "unknown"
    }
}

take_lock

if [ "$clean_build_dirs" = 1 ]; then
    [ -n "$lease" ] && rm -f "$root/$leases_name/$lease"
    if [ -n "$(live_leases "$root")" ]; then
        log "Keeping the build folders of $root: another build is using it"
        exit 0
    fi
    log "Removing build folders from $root"
    rm -rf "$root/buildtrees" "$root/packages"
    exit 0
fi

# The shared clone keeps the full history: overrides may point at port versions much
# older than the baseline, and other apps sharing DIR may need older ones still. Clones
# an earlier version of this script left shallow are completed on first use.
if [ ! -d "$store" ]; then
    rm -rf "$store.tmp"
    log "Cloning vcpkg into $store"
    git clone --bare https://github.com/microsoft/vcpkg "$store.tmp" >&2
    mv "$store.tmp" "$store"
elif [ -f "$store/shallow" ]; then
    log "Completing the history of $store"
    git -C "$store" fetch --unshallow origin '+refs/heads/master:refs/heads/master' >&2
fi

if ! git -C "$store" cat-file -e "$commit^{commit}" 2> /dev/null; then
    log "Fetching vcpkg to get $commit"
    git -C "$store" fetch origin '+refs/heads/master:refs/heads/master' >&2
fi
if ! git -C "$store" cat-file -e "$commit^{commit}" 2> /dev/null; then
    git -C "$store" fetch origin "$commit" >&2
fi
git -C "$store" cat-file -e "$commit^{commit}"

# True when the .git file of worktree $1 names metadata that is gone, as after vcpkg_git
# was cloned again. Any other git error is left to stop the script further down.
worktree_metadata_gone() {
    local gitdir
    [ -f "$1/.git" ] || return 1
    gitdir="$(sed -n 's/^gitdir: //p' "$1/.git" | tr -d '\r')"
    [ -n "$gitdir" ] || return 1
    case "$gitdir" in
        /* | [A-Za-z]:*) ;;
        *) gitdir="$1/$gitdir" ;;  # worktree.useRelativePaths
    esac
    [ ! -d "$gitdir" ]
}

# The stamp is written only once the checkout completed, so a folder without it was
# left half-made by an interrupted run and cannot be trusted. git leaves the worktree of
# an interrupted checkout locked, and removing a locked worktree takes --force twice.
if [ -d "$root" ] && [ ! -f "$root/$stamp_name" ]; then
    log "$root was left incomplete; recreating it"
    git -C "$store" worktree remove --force --force "$root" >&2 || rm -rf "$root"
fi
# The leases live in the folder, so removing it while another build holds one would pull
# the folder from under that build and drop its lease.
if [ -d "$root" ] && worktree_metadata_gone "$root"; then
    if [ -n "$(live_leases "$root")" ]; then
        log "$root lost its git metadata while another build is using it; run again once that build ends"
        exit 1
    fi
    log "$root is not a usable worktree of $store; recreating it"
    rm -rf "$root"
fi
head=""
if [ -d "$root" ]; then
    head="$(git -C "$root" rev-parse HEAD)"
fi

if [ ! -d "$root" ]; then
    git -C "$store" worktree prune
    log "Creating $root at $commit"
    # prune keeps the locked entry an interrupted add leaves behind, and git refuses to add
    # a worktree on such a path unless forced twice.
    git -C "$store" worktree add --force --force --detach "$root" "$commit" >&2
elif [ "$head" != "$commit" ]; then
    # Someone moved it. Put it back, and drop the tool so it is bootstrapped again.
    log "$root was not at $commit; checking it out again"
    git -C "$root" checkout --force --detach "$commit" >&2
    rm -f "$root/vcpkg" "$root/vcpkg.exe"
else
    log "Using $root at $commit"
fi
touch "$root/$stamp_name"
mkdir -p "$downloads"

mkdir -p "$root/$leases_name"
lease="$(hostname)-$$-$(date +%s)"
touch "$root/$leases_name/$lease"

# Only folders carrying the stamp were made by this script; anything else is left alone.
for dir in "$base"/vcpkg_*; do
    name="$(basename "$dir")"
    [[ "$name" =~ ^vcpkg_[0-9a-f]{8}$ ]] || continue
    [ "$dir" = "$root" ] && continue
    [ -f "$dir/$stamp_name" ] || continue
    [ -n "$(live_leases "$dir")" ] && continue
    if [ -n "$(find "$dir/$stamp_name" -mtime +"$keep_days")" ]; then
        log "Removing $dir, unused for more than $keep_days days"
        git -C "$store" worktree remove --force "$dir" >&2 || rm -rf "$dir" || log "Could not remove $dir; leaving it for the next run"
    fi
done
git -C "$store" worktree prune

echo "VCPKG_ROOT=$(native_path "$root")"
echo "VCPKG_COMMIT=$commit"
echo "VCPKG_DOWNLOADS=$(native_path "$downloads")"
echo "VCPKG_LEASE=$lease"
