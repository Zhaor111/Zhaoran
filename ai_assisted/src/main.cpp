#include "self_test.hpp"
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "shell32.lib")
#endif
#endif
using namespace sg;
static const char *HELP = R"HELP(
学生成绩管理系统 B（模拟 AI 为主 + 人工辅助；控制台 UTF-8）
所有含空格的参数用英文双引号包围；代码区分大小写；路径也可用双引号。
默认账号：admin / Admin@123；teacher1 / Teach@123；stu1 / Stu@123
第二班：teacher2 / Teach@123；stu4 / Stu@123。其余 stu2、stu3 密码 Stu@123。

【通用】
  login 账号 密码                  登录（控制台输入会显示，请勿用真实密码）
  logout                          退出当前账号
  me                              当前账号和个人备案信息
  catalog                         选修科目、可访问班级
  passwd 旧密码 新密码            自主改密（6—100 字符）
  history                         本人登录成功/失败记录
  help / quit                     帮助 / 退出程序
【学生：本人只读】
  grades [科目代码]                本人全部或单科成绩，及已录总分/均分/GPA
  rank-me                         本人班内总分、均分、各科排名
  export-me [科目代码]             筛选导出本人 TXT 成绩单
【教师：仅所辖班；管理员：全校】
  students 班级 [关键字]           列表/学号姓名账号联系方式模糊检索
  student-edit 学号 姓名 性别 年级 班级 联系方式
                                  编辑学生信息，教师不能转班
  student-grades 学号 [科目代码]   指定学生成绩
  class-grades 班级                班级全科成绩列表
  score 学号 科目 成绩            新增/修改成绩（0—100 有限数字）
  score-delete 学号 科目 CONFIRM   删除一项成绩
  import-grades 文件路径          空白分隔：学号 科目 成绩，一行一项
                                  任一非法/重复/越权则整批不写入
  rank 班级 total|mean|科目 [asc|desc]
                                  升降序显示；学业名次始终按高分优先
  stats 班级                      各科均分极值、及格/不及格人数和及格率
  chart 班级 科目                 生成浏览器可开 HTML（内嵌 SVG 饼图/柱图）
  export students|grades|rank|stats 班级 [排名指标] [asc|desc]
                                  分类命名 TXT 文件；默认 total desc
  logs [检索关键字]               教师本人日志；管理员全部日志
  export-logs [检索关键字]        按上述权限导出日志
【仅管理员】
  users                           查询全部账号与教师资料
  add-student 账号 初始密码 学号 姓名 班级 性别 年级 联系方式
  add-teacher 账号 初始密码 工号 姓名 班级列表
                                  班级列表如 C1,C2
  import-users 文件                每行：student + add-student 参数，或
                                  teacher + add-teacher 参数；整批原子校验
  user-enable 账号1,账号2          批量启用学生/教师
  user-disable 账号1,账号2         批量禁用学生/教师（旧会话随即失效）
  user-delete 账号1,账号2 CONFIRM  批量删除（关联资料和学生成绩同步删除）
  reset-password 账号 新密码      重置任意角色密码
  teacher-edit 工号 姓名 班级列表  修改教师资料/辖班
  class-add 班级代码 名称          新增班级
  class-edit 班级代码 名称         改班级名称
  class-delete 班级代码 CONFIRM    删空班级；有关联时拒绝
  subject-add 科目代码 名称        新增科目，默认全体学生统一选修
  subject-edit 科目代码 名称       改科目名称
  subject-delete 科目代码 CONFIRM  删科目及关联成绩
  backup                          备份账号/资料/成绩及日志副本
  restore 文件路径 CONFIRM        校验备份、保存恢复前副本再覆盖；成功退出登录
  logs-clear CONFIRM              清空日志并保留“清空”操作记录

统计口径：统一每科 1 学分；GPA：<60 为0，60—89 为(分数-50)/10，>=90 为4。
缺成绩不按0分；仅完整成绩学生参与总分/均分排名；单科只排已录学生。
并列竞争名次为 1,1,3；学生仅看到本人名次。所有查询均使用即时数据。
重要删除/恢复必须在命令尾输入 CONFIRM；日志不记录密码。
)HELP";
// 命令分词（双引号内空格算一个参数）
static std::vector<string> tokenize(const string &line) {
    std::vector<string> out;
    string token;
    bool quoted = false, started = false;
    for (unsigned char c : line) {
        if (c == '\"') {
            quoted = !quoted;
            started = true;
        } else if (std::isspace(c) && !quoted) {
            if (started) {
                out.push_back(token);
                token.clear();
                started = false;
            }
        } else {
            token += char(c);
            started = true;
        }
    }
    require(!quoted, "双引号未闭合");
    if (started)
        out.push_back(token);
    return out;
}
// 把剩余 args 用 quoted 拼回字符串
static string rejoin(const std::vector<string> &args, size_t start) {
    std::ostringstream o;
    for (size_t i = start; i < args.size(); ++i)
        o << std::quoted(args[i]) << ' ';
    return o.str();
}
// 启动参数解析（Windows 下要把宽字符转 UTF-8）
static std::vector<string> commandArguments(int argc, char **argv) {
    std::vector<string> out;
#ifdef _WIN32
    (void)argc;
    (void)argv;
    int wideCount = 0;
    wchar_t **wideArgs = CommandLineToArgvW(GetCommandLineW(), &wideCount);
    require(wideArgs != nullptr, "无法读取 Unicode 启动参数");
    struct WideArgumentsOwner {
        wchar_t **value;
        ~WideArgumentsOwner() {
            LocalFree(value);
        }
    } owner{wideArgs};
    out.reserve(static_cast<size_t>(wideCount));
    for (int i = 0; i < wideCount; ++i) {
        int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wideArgs[i], -1, nullptr, 0,
                                       nullptr, nullptr);
        require(size > 0, "启动参数不是有效 Unicode");
        string arg(static_cast<size_t>(size), '\0');
        require(WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wideArgs[i], -1, arg.data(),
                                    size, nullptr, nullptr) == size,
                "启动参数 UTF-8 转换失败");
        arg.pop_back();
        out.push_back(std::move(arg));
    }
#else
    for (int i = 0; i < argc; ++i)
        out.emplace_back(argv[i]);
#endif
    return out;
}
// 主函数：启动参数 → 命令循环 → 逐条调 service
int main(int argc, char **argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    try {
        const auto arguments = commandArguments(argc, argv);
        fs::path data = "data";
        for (size_t i = 1; i < arguments.size(); ++i) {
            string arg = arguments[i];
            if (arg == "--self-test")
                return selfTest();
            if (arg == "--data") {
                require(i + 1 < arguments.size(), "--data 缺少路径");
                data = fs::u8path(arguments[++i]);
            } else if (arg == "--help") {
                std::cout << HELP;
                return 0;
            } else
                throw std::runtime_error("未知启动参数：" + arg);
        }
        SchoolService service(data);
        Session session;
        std::cout << "学生成绩管理系统 B | 模拟 AI 为主 + 人工辅助\n输入 help "
                     "查看完整中文指令；数据目录："
                  << fs::absolute(data).u8string() << '\n';
        string line;
        while (std::cout << '[' << (session.login.empty() ? "未登录" : session.login) << "]> " &&
               std::getline(std::cin, line)) {
            std::vector<string> v;
            string cmd = "parse";
            try {
                v = tokenize(line);
                if (v.empty())
                    continue;
                cmd = v[0];
                auto arity = [&](size_t lo, size_t hi) {
                    require(v.size() >= lo && v.size() <= hi, "参数数量不正确，请输入 help");
                };
                auto sortAsc = [&](size_t i) {
                    if (v.size() <= i)
                        return false;
                    require(v[i] == "asc" || v[i] == "desc", "排序必须为 asc 或 desc");
                    return v[i] == "asc";
                };
                auto showPath = [](const fs::path &p) {
                    std::cout << "已保存：" << fs::absolute(p).u8string() << '\n';
                };
                if (cmd == "help") {
                    arity(1, 1);
                    std::cout << HELP;
                } else if (cmd == "quit") {
                    arity(1, 1);
                    if (!session.login.empty())
                        service.logout(session);
                    break;
                } else if (cmd == "login") {
                    arity(3, 3);
                    session = service.login(v[1], v[2]);
                    std::cout << "登录成功。\n";
                } else if (cmd == "logout") {
                    arity(1, 1);
                    service.logout(session);
                    session = {};
                    std::cout << "已退出登录。\n";
                } else if (cmd == "me") {
                    arity(1, 1);
                    std::cout << service.me(session);
                } else if (cmd == "catalog") {
                    arity(1, 1);
                    std::cout << service.catalog(session);
                } else if (cmd == "passwd") {
                    arity(3, 3);
                    service.changePassword(session, v[1], v[2]);
                    std::cout << "密码已修改。\n";
                } else if (cmd == "history") {
                    arity(1, 1);
                    std::cout << service.logs(session, "", true);
                } else if (cmd == "grades") {
                    arity(1, 2);
                    std::cout << service.ownGrades(session, v.size() == 2 ? v[1] : "all");
                } else if (cmd == "rank-me") {
                    arity(1, 1);
                    std::cout << service.ownRank(session);
                } else if (cmd == "export-me") {
                    arity(1, 2);
                    showPath(service.exportOwn(session, v.size() == 2 ? v[1] : "all"));
                } else if (cmd == "students") {
                    arity(2, 3);
                    std::cout << service.students(session, v[1], v.size() == 3 ? v[2] : "");
                } else if (cmd == "student-edit") {
                    arity(7, 7);
                    service.editStudent(session, v[1], v[2], v[3], v[4], v[5], v[6]);
                    std::cout << "学生资料已更新。\n";
                } else if (cmd == "student-grades") {
                    arity(2, 3);
                    std::cout << service.grades(session, v[1], v.size() == 3 ? v[2] : "all");
                } else if (cmd == "class-grades") {
                    arity(2, 2);
                    std::cout << service.classGrades(session, v[1]);
                } else if (cmd == "score") {
                    arity(4, 4);
                    service.setGrade(session, v[1], v[2], scoreNumber(v[3]));
                    std::cout << "成绩已保存。\n";
                } else if (cmd == "score-delete") {
                    arity(4, 4);
                    service.deleteGrade(session, v[1], v[2], v[3] == "CONFIRM");
                    std::cout << "成绩已删除。\n";
                } else if (cmd == "import-grades") {
                    arity(2, 2);
                    service.importGrades(session, fs::u8path(v[1]));
                    std::cout << "成绩整批导入成功。\n";
                } else if (cmd == "rank") {
                    arity(3, 4);
                    std::cout << service.rank(session, v[1], v[2], sortAsc(3));
                } else if (cmd == "stats") {
                    arity(2, 2);
                    std::cout << service.stats(session, v[1]);
                } else if (cmd == "chart") {
                    arity(3, 3);
                    showPath(service.chart(session, v[1], v[2]));
                } else if (cmd == "export") {
                    arity(3, 5);
                    showPath(service.exportClass(session, v[1], v[2], v.size() > 3 ? v[3] : "total",
                                                 sortAsc(4)));
                } else if (cmd == "logs") {
                    arity(1, 2);
                    std::cout << service.logs(session, v.size() == 2 ? v[1] : "");
                } else if (cmd == "export-logs") {
                    arity(1, 2);
                    showPath(service.exportLogs(session, v.size() == 2 ? v[1] : ""));
                } else if (cmd == "users") {
                    arity(1, 1);
                    std::cout << service.accounts(session);
                } else if (cmd == "add-student") {
                    arity(9, 9);
                    service.addUsers(session, "student " + rejoin(v, 1));
                    std::cout << "学生账号已创建。\n";
                } else if (cmd == "add-teacher") {
                    arity(6, 6);
                    service.addUsers(session, "teacher " + rejoin(v, 1));
                    std::cout << "教师账号已创建。\n";
                } else if (cmd == "import-users") {
                    arity(2, 2);
                    service.importUsers(session, fs::u8path(v[1]));
                    std::cout << "账号整批导入成功。\n";
                } else if (cmd == "user-enable" || cmd == "user-disable" || cmd == "user-delete") {
                    arity(cmd == "user-delete" ? 3 : 2, cmd == "user-delete" ? 3 : 2);
                    service.usersAction(session, cmd.substr(5), split(v[1]),
                                        v.size() == 3 && v[2] == "CONFIRM");
                    std::cout << "批量账号操作成功。\n";
                } else if (cmd == "reset-password") {
                    arity(3, 3);
                    service.resetPassword(session, v[1], v[2]);
                    std::cout << "密码已重置。\n";
                } else if (cmd == "teacher-edit") {
                    arity(4, 4);
                    service.editTeacher(session, v[1], v[2], v[3]);
                    std::cout << "教师资料已更新。\n";
                } else if (cmd.rfind("class-", 0) == 0 || cmd.rfind("subject-", 0) == 0) {
                    arity(3, 3);
                    auto pos = cmd.find('-');
                    auto action = cmd.substr(pos + 1);
                    service.catalogChange(session, cmd.substr(0, pos), action, v[1],
                                          action == "delete" ? "" : v[2], v[2] == "CONFIRM");
                    std::cout << "目录更新成功。\n";
                } else if (cmd == "backup") {
                    arity(1, 1);
                    showPath(service.backup(session));
                } else if (cmd == "restore") {
                    arity(3, 3);
                    service.restore(session, fs::u8path(v[1]), v[2] == "CONFIRM");
                    session = {};
                    std::cout << "数据恢复成功；请重新登录。\n";
                } else if (cmd == "logs-clear") {
                    arity(2, 2);
                    service.clearLogs(session, v[1] == "CONFIRM");
                    std::cout << "日志已清空，保留本次清空记录。\n";
                } else
                    throw std::runtime_error("未知命令，请输入 help");
            } catch (const std::exception &e) {
                std::cerr << "错误：" << e.what() << '\n';
                try {
                    service.failure(session, identifier(cmd) ? cmd : "invalid-command");
                } catch (const std::exception &logError) {
                    std::cerr << "日志写入失败：" << logError.what() << '\n';
                }
            }
        }
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "启动失败：" << e.what() << '\n';
        return 1;
    }
}
