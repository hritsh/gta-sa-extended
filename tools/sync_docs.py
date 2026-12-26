#!/usr/bin/env python3
"""Sync CHANGELOG.md (and VERSION) into README.md and docs/index.html.

Run manually (`python3 tools/sync_docs.py`) or automatically via GitHub Actions
(`.github/workflows/sync-docs.yml`) whenever a fix or release is pushed.
"""
import html
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CHANGELOG_PATH = os.path.join(ROOT, "CHANGELOG.md")
README_PATH = os.path.join(ROOT, "README.md")
INDEX_PATH = os.path.join(ROOT, "docs", "index.html")
VERSION_PATH = os.path.join(ROOT, "VERSION")


def parse_changelog(md_text):
    """Parse Keep-a-Changelog sections: list of {version, date, groups: [(heading, [items])]}."""
    entries = []
    cur = None
    cur_group = None
    for raw in md_text.splitlines():
        line = raw.rstrip()
        m_ver = re.match(r"^## \[([^\]]+)\](?:\s*-\s*(.+))?$", line)
        if m_ver:
            cur = {"version": m_ver.group(1).strip(), "date": (m_ver.group(2) or "").strip(), "groups": []}
            entries.append(cur)
            cur_group = None
            continue
        if cur is None:
            continue
        m_grp = re.match(r"^### (.+)$", line)
        if m_grp:
            cur_group = (m_grp.group(1).strip(), [])
            cur["groups"].append(cur_group)
            continue
        m_item = re.match(r"^- (.+)$", line)
        if m_item:
            item = m_item.group(1).strip()
            if item.lower() in ("_no unreleased changes yet._", "no unreleased changes yet."):
                continue
            if cur_group is None:
                cur_group = ("Changes", [])
                cur["groups"].append(cur_group)
            cur_group[1].append(item)
    return entries


def md_inline_to_html(text):
    """Convert basic markdown inline formatting (code, bold, links) to safe HTML."""
    esc = html.escape(text, quote=False)
    # Links: [label](url)
    esc = re.sub(r"\[([^\]]+)\]\((https?://[^)]+)\)", r'<a href="\2" target="_blank" rel="noopener">\1</a>', esc)
    # Inline code: `code`
    esc = re.sub(r"`([^`]+)`", r"<code>\1</code>", esc)
    # Bold: **text**
    esc = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", esc)
    # Italic: _text_
    esc = re.sub(r"\b_([^_]+)_\b", r"<em>\1</em>", esc)
    return esc


def render_readme_changelog(entries, max_entries=5):
    lines = []
    shown = 0
    for e in entries:
        if e["version"].lower() == "unreleased" and not any(g[1] for g in e["groups"]):
            continue
        date_str = f" ({e['date']})" if e["date"] else ""
        lines.append(f"### `{e['version']}`{date_str}")
        for grp, items in e["groups"]:
            if not items:
                continue
            lines.append(f"**{grp}**")
            for it in items:
                lines.append(f"- {it}")
            lines.append("")
        shown += 1
        if shown >= max_entries:
            break
    lines.append("See the full history in [CHANGELOG.md](CHANGELOG.md).")
    return "\n".join(lines).strip()


def render_html_changelog(entries, max_entries=8):
    parts = []
    shown = 0
    for e in entries:
        if e["version"].lower() == "unreleased" and not any(g[1] for g in e["groups"]):
            continue
        ver = html.escape(e["version"])
        date = html.escape(e["date"]) if e["date"] else "Pending"
        badge_cls = "tag-unreleased" if e["version"].lower() == "unreleased" else "tag-release"
        parts.append('        <div class="cl-entry">')
        parts.append(
            f'          <div class="cl-head"><span class="cl-ver {badge_cls}">{ver}</span>'
            f'<span class="cl-date">{date}</span></div>'
        )
        for grp, items in e["groups"]:
            if not items:
                continue
            parts.append(f'          <div class="cl-group-title">{html.escape(grp)}</div>')
            parts.append('          <ul class="cl-list">')
            for it in items:
                parts.append(f"            <li>{md_inline_to_html(it)}</li>")
            parts.append("          </ul>")
        parts.append("        </div>")
        shown += 1
        if shown >= max_entries:
            break
    return "\n".join(parts)


def replace_block(path, start_marker, end_marker, replacement):
    if not os.path.exists(path):
        return False
    orig = open(path, "r", encoding="utf-8").read()
    pattern = re.compile(re.escape(start_marker) + r".*?" + re.escape(end_marker), re.DOTALL)
    if not pattern.search(orig):
        print(f"warning: markers not found in {path}", file=sys.stderr)
        return False
    updated = pattern.sub(f"{start_marker}\n{replacement}\n{end_marker}", orig, count=1)
    if updated != orig:
        open(path, "w", encoding="utf-8").write(updated)
        return True
    return False


def main():
    if not os.path.exists(CHANGELOG_PATH):
        print("error: CHANGELOG.md not found", file=sys.stderr)
        return 1
    entries = parse_changelog(open(CHANGELOG_PATH, "r", encoding="utf-8").read())
    changed = []
    if replace_block(README_PATH, "<!-- CHANGELOG:START -->", "<!-- CHANGELOG:END -->", render_readme_changelog(entries)):
        changed.append("README.md")
    if replace_block(INDEX_PATH, "<!-- CHANGELOG:START -->", "<!-- CHANGELOG:END -->", render_html_changelog(entries)):
        changed.append("docs/index.html")
    # Update latest release tag badge if present in docs/index.html
    latest_ver = next((e["version"] for e in entries if e["version"].lower() != "unreleased"), None)
    if latest_ver and os.path.exists(INDEX_PATH):
        txt = open(INDEX_PATH, "r", encoding="utf-8").read()
        new_txt = re.sub(
            r'(<span class="sync-latest-ver">)[^<]+(</span>)',
            rf"\g<1>{html.escape(latest_ver)}\g<2>",
            txt,
        )
        if new_txt != txt:
            open(INDEX_PATH, "w", encoding="utf-8").write(new_txt)
            if "docs/index.html" not in changed:
                changed.append("docs/index.html")
    if changed:
        print("Synced:", ", ".join(changed))
    else:
        print("Already up to date.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
