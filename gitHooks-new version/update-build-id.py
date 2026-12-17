#----------------------------------------------------------------------------------------
# Increment BUILD_ID in Version.h files belonging to directories containing staged 
# changes to .cpp or .h files.
#----------------------------------------------------------------------------------------
#!/usr/bin/env python3

import re
import subprocess
import sys
from pathlib import Path


def get_changed_directories():

    result = subprocess.run(
        ['git', 'diff', '--cached', '--name-only', '-z',
         '--diff-filter=ACMR'],
        capture_output=True,
        check=True
    )

    directories = set()

    for filename in result.stdout.decode(
        'utf-8', errors='surrogateescape'
    ).split('\0'):

        if not filename:
            continue

        path = Path(filename)

        if path.suffix.lower() in ('.cpp', '.h'):
            directories.add(path.parent)

    return sorted(directories)


def increment_build_id(file_path):

    pattern = r'(\bconstexpr\s+int\s+BUILD_ID\s*=\s*)(\d+)(\s*;)'

    with open(file_path, 'r') as file:
        content = file.read()

    match = re.search(pattern, content)

    if not match:
        print(f"Error: BUILD_ID not found in '{file_path}'.")
        return False

    current_value = int(match.group(2))
    new_value = current_value + 1

    updated_content = (
        content[:match.start(2)] +
        str(new_value) +
        content[match.end(2):]
    )

    with open(file_path, 'w') as file:
        file.write(updated_content)

    print(f"Updated {file_path}: {current_value} -> {new_value}")

    return True


def main():

    directories = get_changed_directories()

    if not directories:
        print("No changed .cpp or .h files. Nothing to update.")
        return 0

    updated_files = set()

    for directory in directories:

        for version_file in directory.glob('*Version.h'):

            if version_file in updated_files:
                continue

            if not increment_build_id(version_file):
                return 1

            updated_files.add(version_file)

            # Stage the modified version file.
            subprocess.run(
                ['git', 'add', '--', str(version_file)],
                check=True
            )

    if not updated_files:
        print("No Version.h files found in changed directories.")

    return 0


if __name__ == "__main__":

    try:
        sys.exit(main())

    except Exception as e:
        print(f"Error: {e}")
        sys.exit(1)