"""Conservative source check for duplicate explicit bindings in QML objects.
Not a QML parser: Qt's compiler remains authoritative. Ignore JS blocks,
comments and quoted strings; inspect normal line/semicolon-delimited bindings.
"""
import re

# Preserve line positions while masking comments and strings.
_MASK = re.compile(r'''//[^\n]*|/\*[\s\S]*?\*/|"(?:\\[\s\S]|[^"\\])*"|'(?:\\[\s\S]|[^'\\])*'|`(?:\\[\s\S]|[^`\\])*`''')
_TOKEN = re.compile(r'''(?P<open>\{)|(?P<close>\})|(?P<binding>(?:^|(?<=[;{]))[ \t]*(?:(?:readonly|default|required)[ \t]+)*(?:property[ \t]+[\w.<>]+[ \t]+)?(?P<name>[A-Za-z_]\w*(?:\.\w+)*)[ \t]*:)''', re.M)
_OBJECT = re.compile(r'\b[A-Z]\w*(?:\.\w+)*\s*$')


def duplicate_bindings(source):
    masked = _MASK.sub(lambda m: re.sub(r'[^\n]', ' ', m.group()), source)
    frames = []
    duplicates = []
    for match in _TOKEN.finditer(masked):
        if match.group('open'):
            # QML types are capitalized; functions/JS literals are not objects.
            before = masked[max(0, match.start()-160):match.start()]
            frames.append({} if _OBJECT.search(before) else None)
        elif match.group('close'):
            if frames:
                frames.pop()
        elif frames and frames[-1] is not None:
            name = match.group('name')
            line = masked.count('\n', 0, match.start('name')) + 1
            seen = frames[-1]
            if name in seen:
                duplicates.append((name, seen[name], line))
            else:
                seen[name] = line
    return duplicates
