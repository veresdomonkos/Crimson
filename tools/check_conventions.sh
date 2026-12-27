#!/bin/sh
# Checks the branch, commit and file conventions in CONTRIBUTING.md. The hooks in .githooks run it on each
# commit and push, and the conventions CI workflow on each pull request.
#
#   check_conventions.sh branch <name>
#   check_conventions.sh message <file>          a commit being made, for the commit-msg hook
#   check_conventions.sh commits <base> <head>   the commits of a branch
#   check_conventions.sh files --cached          the staged changes
#   check_conventions.sh files <base>...<head>   a branch's changes
#   check_conventions.sh push                    what is being pushed, for the pre-push hook
#
# It lists every problem it finds, and exits with 1 if there were any.

set -u

max_subject_length=100
branch_pattern='(feature|improvement|fix|refactor|chore|docs)/[a-z0-9]+(-[a-z0-9]+)*'
failed=0

fail()
{
    printf '%s\n' "$@" >&2
    failed=1
}

usage()
{
    printf '%s\n' "Usage: $0 branch <name> | message <file> | commits <base> <head> | files --cached | files <base>...<head> | push" >&2
    exit 2
}

check_branch()
{
    name=$1

    if [ "$name" = main ]; then
        fail "Commits don't go on main. Make a branch for the issue:" \
             "  gh issue develop <number> --name feature/<short-name> --base main --checkout"
        return
    fi

    # The branches that GitHub's Revert button makes
    case $name in
        revert-[0-9]*-*) return ;;
    esac

    if ! printf '%s\n' "$name" | grep -Eqx "$branch_pattern"; then
        fail "Branch '$name' has to be feature/, improvement/, fix/, refactor/, chore/ or docs/, then a lowercase name with hyphens." \
             "Rename it with: git branch -m <prefix>/<short-name>"
    fi
}

# Checks a message as git will keep it, without comments. What it is, for the errors, is the second argument.
check_message_text()
{
    message=$(printf '%s\n' "$1" | tr -d '\r' | sed '/./,$!d')
    what=$2
    subject=$(printf '%s\n' "$message" | sed -n 1p)
    second=$(printf '%s\n' "$message" | sed -n 2p)

    # Messages git writes itself
    case $subject in
        'Revert "'* | 'Reapply "'*) return ;;
    esac

    if [ -z "$subject" ]; then
        fail "$what: the subject is empty."
        return
    fi

    case $subject in
        [ABCDEFGHIJKLMNOPQRSTUVWXYZ]*) fail "$what: the subject starts in lowercase: $subject" ;;
    esac

    case $subject in
        *.) fail "$what: the subject can't end with a period: $subject" ;;
    esac

    # Characters, not bytes: the bytes that continue a UTF-8 character aren't counted
    length=$(($(printf '%s' "$subject" | LC_ALL=C tr -d '\200-\277' | wc -c)))
    if [ "$length" -gt "$max_subject_length" ]; then
        fail "$what: the subject is $length characters, at most $max_subject_length fit. Move the rest to the body: $subject"
    fi

    if [ -n "$second" ]; then
        fail "$what: leave a blank line between the subject and the body."
    fi
}

check_message()
{
    if ! message=$(cat "$1"); then
        fail "Can't read the commit message in $1."
        return
    fi

    # Git removes comments only from a message that went through an editor, and sets GIT_EDITOR to ':' when none does
    if [ "${GIT_EDITOR:-}" != : ]; then
        comment=$(git config --get core.commentChar)
        case $comment in
            '' | auto) comment='#' ;;
        esac

        # Everything below the scissors line, which commit --verbose adds, goes too
        message=$(printf '%s\n' "$message" | comment=$comment awk '
            index($0, ENVIRON["comment"] " ------------------------ >8") == 1 { exit }
            index($0, ENVIRON["comment"]) != 1')
    fi

    # These are made while working and squashed away later. Merges are git's own.
    case $message in
        'fixup! '* | 'squash! '* | 'amend! '* | 'Merge branch '* | 'Merge remote-tracking branch '* | \
        'Merge pull request '* | 'Merge tag '* | 'Merge commit '*) return ;;
    esac

    check_message_text "$message" "Commit message"
}

# Merges are left out, as git writes their messages
check_commits()
{
    if ! commits=$(git rev-list --no-merges "$1..$2"); then
        fail "git rev-list $1..$2 failed."
        return
    fi

    for commit in $commits; do
        if ! message=$(git log -1 --encoding=UTF-8 --format=%B "$commit"); then
            fail "git log of $commit failed."
            continue
        fi

        short=$(printf '%.9s' "$commit")
        case $message in
            'fixup! '* | 'squash! '* | 'amend! '*)
                fail "$short: squash this commit into the one it belongs to before merging (git rebase -i --autosquash)." ;;
            *) check_message_text "$message" "$short" ;;
        esac
    done
}

# The files that have to end with a newline. The editor's own files (.mat, .meta, .scene, ...) are left out,
# so that saving one never fails a commit.
needs_final_newline()
{
    case $1 in
        *.cpp | *.hpp | *.h | *.c | *.rc | *.hlsl | *.hlsli | *.cmake | *.txt | *.md | *.yml | *.yaml | *.json | *.ps1 | *.sh | \
        .gitattributes | .gitignore | .gitmodules | .githooks/*) return 0 ;;
        *) return 1 ;;
    esac
}

# The names that CONTRIBUTING.md gives paths, for files that are new or renamed
check_name()
{
    case $1 in
        engine/*/resources/shaders/crimson/*.hlsli) return ;;
        engine/*/resources/*)
            printf '%s\n' "${1##*/}" | grep -Eqx '(S|M|SM|T|SC)_[A-Z][A-Za-z0-9]*(\.[a-z]+)+' ||
                fail "$1: the engine's assets are named S_, M_, SM_, T_ or SC_, then a PascalCase name." ;;
        engine/*.cpp | engine/*.hpp | editor/*.cpp | editor/*.hpp | tests/*.cpp | tests/*.hpp)
            printf '%s\n' "$1" | grep -Eqx '([a-z0-9_]+/)*[a-z0-9_]+\.(cpp|hpp)' ||
                fail "$1: paths of sources are snake_case." ;;
    esac
}

# The submodules and the code copied into external/ keep their own style. From the top, wherever this runs.
diff_names()
{
    git -c core.quotepath=off diff --no-renames --name-only --diff-filter="$1" "$2" -- ':/' ':(top,exclude)external'
}

check_files()
{
    # The staged version with --cached, otherwise the branch's
    case ${1:-} in
        --cached) version=: ;;
        *...?*) version=${1#*...}: ;;
        *) usage ;;
    esac

    # Only added lines, by the whitespace rules in .gitattributes. It exits with 2 when it finds some.
    problems=$(git -c core.quotepath=off diff --check "$1" -- ':/' ':(top,exclude)external')
    status=$?
    if [ "$status" -eq 2 ]; then
        fail "Added lines with trailing whitespace, a CR, or tabs for indentation:" "$problems" ""
    elif [ "$status" -ne 0 ]; then
        fail "git diff --check $1 failed."
        return
    fi

    if ! changed=$(diff_names AMT "$1") || ! added=$(diff_names A "$1"); then
        fail "git diff $1 failed."
        return
    fi

    while IFS= read -r path; do
        needs_final_newline "$path" || continue

        if ! size=$(git cat-file -s "$version$path"); then
            fail "git cat-file of $path failed."
            continue
        fi

        [ "$size" -eq 0 ] || [ "$(git cat-file -p "$version$path" | tail -c 1 | wc -l)" -eq 1 ] ||
            fail "$path: doesn't end with a newline."
    done <<EOF
$changed
EOF

    while IFS= read -r path; do
        check_name "$path"
    done <<EOF
$added
EOF
}

# Reads what git gives the pre-push hook, a line for each ref: <local ref> <local id> <remote ref> <remote id>
check_push()
{
    while read -r _ _ remote _; do
        if [ "$remote" = refs/heads/main ]; then
            fail "Nothing is pushed to main directly. Push a branch and open a pull request."
        fi
    done
}

command=${1:-}
[ $# -gt 0 ] && shift

case $command in
    branch) check_branch "${1:-}" ;;
    message) [ $# -eq 1 ] || usage; check_message "$1" ;;
    commits) [ $# -eq 2 ] || usage; check_commits "$1" "$2" ;;
    files) check_files "$@" ;;
    push) check_push ;;
    *) usage ;;
esac

exit $failed
