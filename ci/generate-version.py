import sys
import os

if __name__ == '__main__':
    version_file = os.path.abspath(os.path.join(os.path.dirname(__file__), "../QtScrcpy/appversion"))

    p = os.popen('git rev-list --tags --max-count=1')
    commit = p.read()
    p.close()

    tag = ''
    if commit.strip():
        p = os.popen('git describe --tags ' + commit + ' 2>/dev/null')
        tag = p.read()
        p.close()

    # fork 仓库可能没有任何 tag，此时保留原版本号，避免写入空版本导致 rc 编译失败
    version = str(tag[1:]).strip()
    if not version:
        if os.path.exists(version_file):
            with open(version_file, 'r') as f:
                version = f.read().strip()
        if not version:
            version = '0.0.0'

    with open(version_file, 'w') as f:
        f.write(version)
    sys.exit(0)
