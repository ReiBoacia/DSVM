"""Audit the product boundary and the read-only entry points in the shared scanner."""
import re
import sys
from pathlib import Path
root=Path(sys.argv[1])
deny=r'\b(?:DeleteFile[AW]?|RemoveDirectory[AW]?|MoveFile\w*|ReplaceFile\w*|SHFileOperation\w*|IFileOperation\w*|SHEmptyRecycleBin\w*|SetFile\w*|SetNamedSecurityInfo\w*|SetSecurityInfo|Reg(?:Set|Create|Delete)\w*|Terminate\w*|CreateProcess\w*|ShellExecute\w*|WinHttp\w*|InternetOpen\w*|WSAStartup|connect|sendto|WriteFile|fwrite|_?wsystem|system|_?[wp]*open|unlink|remove|rename)\s*\('
cmake=(root/"CMakeLists.txt").read_text(encoding="utf8")
assert not re.search(r'execution|DSVM_EXEC_|DSVM_CLEANUP_TEST_LAB_ONLY|cleanup-safety|cleanup/preview',cmake,re.I)
assert 'execution.rc' not in (root/"src/gui/app.rc").read_text()
sources=set(re.findall(r'src/[\w/]+\.c\b',cmake))
assert {'src/cli/cleanup.c','src/gui/cleanup_page.c','src/cleanup/detect.c','src/cleanup/accounting.c'}<=sources
files=[root/p for p in sources if p.startswith(("src/cleanup/","src/scanner/","src/platform/windows/")) or p in {"src/cli/cleanup.c","src/gui/cleanup_page.c"}]
for p in sources:
    code=(root/p).read_text(encoding="utf8")
    assert "cache_move" not in p and "cache_fixture" not in p
    if p.endswith("cache_estimate.c"):
        assert not re.search(deny,code,re.I) and "DELETE" not in code
    assert not re.search(r'execution\.h|\bex_(?:inventory|detect|capability|execute|dispatch|plan|mutation_supported)\b|exec_ui_show|SetFileInformationByHandle|SHEmptyRecycleBin|SHFileOperation|IFileOperation',code),p
    if p=="src/cli/main.c":assert not re.search("cleanup (execute|history|preview)",code)
for f in files:
    code=f.read_text(encoding="utf8")
    if f.name=="cleanup_page.c":
        launch='ShellExecuteW(a->hwnd,L"open",L"ms-settings:storagesense",NULL,NULL,SW_SHOWNORMAL)'
        assert code.count(launch)==1 and 'id==CU_STORAGE && (p->scope==CU_SYSTEM || p->scope==CU_ALL)' in code
        code=code.replace(launch,'0')
    assert not re.search(deny,code,re.I),f
    if f.name=="rules.c":
        assert len(re.findall(r'\bReadFile\s*\(',code))==1
        assert 'ds_guard_open(full,GENERIC_READ,false,&g)' in code and 'L".rules"' in code
    else:assert not re.search(r'\bReadFile\s*\(',code),f
    assert not re.search(r'\b(?:GENERIC_WRITE|FILE_WRITE_DATA|DELETE|WRITE_DAC|FILE_WRITE_ATTRIBUTES|CREATE_ALWAYS|TRUNCATE_EXISTING)\b',code),f
assert not re.search("cache_move|cache_fixture",cmake)
assert "FSCTL_READ_USN_JOURNAL" not in (root/"src/index/journal.c").read_text()
print(len(files),"active source files checked")
