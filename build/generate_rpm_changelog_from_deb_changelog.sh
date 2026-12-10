#!/bin/bash

##
 # @file build/generate_rpm_changelog_from_deb_changelog.sh
 # @brief Reads a Debian changelog and prints it as the entries of a spec file %changelog
 #
 # Used for the packages whose release notes are only written in their
 # debian.changelog (the Linux extensions), so that the rpm changelog is
 # generated from the same source instead of being written twice.
##

if [ "$#" -ne 1 ] || [ ! -r "$1" ]; then
    echo " $0 [debian.changelog path]" >&2
    exit 1
fi

LC_ALL=C awk '
# entry header: "package (version) distribution; urgency=..."
/^[a-z0-9][a-z0-9+.-]* \([^)]+\)/ {
    version = $2
    gsub(/[()]/, "", version)
    items = ""
    next
}
# entry trailer: " -- Name <email>  Wed, 09 Dec 2026 16:05:00 +0100"
/^ -- / {
    author = $0
    sub(/^ -- /, "", author)
    sub(/>.*$/, ">", author)
    when = $0
    sub(/^.*>[ \t]+/, "", when)
    split(when, d, /[ ,]+/)
    if (version != "") {
        # rpm format: "* Wed Dec 09 2026 Name <email> - version"
        printf "* %s %s %02d %s %s - %s\n", d[1], d[3], d[2], d[4], author, version
        printf "%s", items
        print ""
    }
    version = ""
    items = ""
    next
}
# change lines "  * text" and their continuation lines "    text"
/^  \* / {
    sub(/^  \* /, "- ")
    items = items $0 "\n"
    next
}
/^   +[^ ]/ {
    sub(/^ +/, "  ")
    items = items $0 "\n"
}
' "$1"
