"""Optional regression: Windows Unicode command-line --data path (Python 3)."""
from pathlib import Path
import subprocess
import uuid

project = Path(__file__).resolve().parents[1]
workspace = project.parents[2]
data = workspace / "work" / "ai_unicode_startup" / ("中文 数据目录_" + uuid.uuid4().hex[:8])
exe = project / "bin" / "ai_grade.exe"
result = subprocess.run(
    [str(exe), "--data", str(data)],
    input="login stu1 Stu@123\nme\ngrades\nquit\n",
    capture_output=True,
    text=True,
    encoding="utf-8",
    timeout=30,
)
assert result.returncode == 0, result.stderr
assert "张三" in result.stdout and "240.00" in result.stdout, result.stdout
assert (data / "school.db").is_file(), data
again = subprocess.run(
    [str(exe), "--data", str(data)],
    input="login admin Admin@123\nusers\nquit\n",
    capture_output=True,
    text=True,
    encoding="utf-8",
    timeout=30,
)
assert again.returncode == 0 and "teacher2" in again.stdout, again.stdout + again.stderr
log = (
    "PASS Unicode and space --data directory created at exact requested path\n"
    "PASS Student login / UTF-8 profile / grade query / exit\n"
    "PASS Restart loads same Unicode directory / administrator query / exit\n"
    f"PATH {data}\n\n"
    + result.stdout
    + again.stdout
)
(project / "unicode_startup_results.txt").write_text(log, encoding="utf-8")
print("RESULT 3/3 Unicode startup regression checks passed")
