#include <iostream>
#include <iomanip>
#include <fstream>
#include <sstream>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <cctype>
#include <csignal>
#include <ctime>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

using namespace std;

const string LOG_FILE   = "toolkit.log";
const string BACKUP_DIR = "Backup";

string currentTimestamp(const char *fmt = "%Y-%m-%d %H:%M:%S") {
    time_t now = time(nullptr);
    struct tm tmv;
    localtime_r(&now, &tmv);
    char buf[64];
    strftime(buf, sizeof(buf), fmt, &tmv);
    return string(buf);
}

string formatTime(time_t t) {
    struct tm tmv;
    localtime_r(&t, &tmv);
    char buf[64];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmv);
    return string(buf);
}

void logOperation(const string &msg) {
    ofstream log(LOG_FILE, ios::app);
    if (log) log << "[" << currentTimestamp() << "] " << msg << "\n";
}

string readLine(const string &prompt) {
    cout << prompt << flush;
    string line;
    if (!getline(cin, line)) {
        cout << "\nInput closed. Exiting toolkit.\n";
        exit(0);
    }
    size_t b = line.find_first_not_of(" \t\r\n");
    if (b == string::npos) return "";
    size_t e = line.find_last_not_of(" \t\r\n");
    return line.substr(b, e - b + 1);
}

bool readInt(const string &prompt, int &value) {
    string line = readLine(prompt);
    if (line.empty()) return false;
    try {
        size_t pos = 0;
        int v = stoi(line, &pos);
        if (pos != line.size()) return false;
        value = v;
        return true;
    } catch (...) {
        return false;
    }
}

bool confirm(const string &question) {
    string a = readLine(question + " (y/n): ");
    return a == "y" || a == "Y" || a == "yes" || a == "YES";
}

void pressEnter() {
    readLine("\nPress Enter to return to the menu...");
}

string runCommand(const string &cmd) {
    string result;
    FILE *pipe = popen(cmd.c_str(), "r");
    if (!pipe) return "Error: could not run command";
    char buffer[256];
    while (fgets(buffer, sizeof(buffer), pipe) != nullptr) result += buffer;
    pclose(pipe);
    while (!result.empty() && (result.back() == '\n' || result.back() == '\r'))
        result.pop_back();
    if (result.empty()) result = "Unavailable";
    return result;
}

bool isSafePath(const string &p) {
    if (p.empty() || p.size() > 200) return false;
    if (p[0] == '/' || p[0] == '~') return false;
    if (p == ".." || p.find("../") == 0 || p.find("/..") != string::npos)
        return false;
    return true;
}

bool validatePath(const string &p) {
    if (!isSafePath(p)) {
        cout << "Error: invalid path. Use a relative name inside the project folder "
                "(no empty names, '/' at the start, '~' or '..').\n";
        return false;
    }
    return true;
}

bool pathExists(const string &p) {
    struct stat st;
    return lstat(p.c_str(), &st) == 0;
}

bool copyFile(const string &src, const string &dst) {
    ifstream in(src, ios::binary);
    if (!in) return false;
    ofstream out(dst, ios::binary);
    if (!out) return false;
    char buf[4096];
    while (in.read(buf, sizeof(buf)) || in.gcount() > 0)
        out.write(buf, in.gcount());
    return out.good();
}

string permString(mode_t m) {
    string s = "---------";
    const char *r = "rwx";
    for (int i = 0; i < 9; i++)
        if (m & (1 << (8 - i))) s[i] = r[i % 3];
    return s;
}

string octalPerm(mode_t m) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%03o", static_cast<unsigned>(m & 0777));
    return string(buf);
}

bool makeDirIfMissing(const string &dir) {
    if (mkdir(dir.c_str(), 0755) == 0) return true;
    if (errno == EEXIST) return true;
    cout << "Error: cannot create directory '" << dir << "': " << strerror(errno) << "\n";
    return false;
}

void reportStatus(pid_t pid, int status) {
    if (WIFEXITED(status))
        cout << "Child (PID " << pid << ") exited normally.\n"
             << "Child Exit Status: " << WEXITSTATUS(status) << "\n";
    else if (WIFSIGNALED(status))
        cout << "Child (PID " << pid << ") was killed by signal " << WTERMSIG(status) << ".\n";
    else
        cout << "Child (PID " << pid << ") ended abnormally.\n";
}

// MODULE 1: SYSTEM INFORMATION
void systemInformation() {
    cout << "\n-------- SYSTEM INFORMATION --------\n";

    string user    = runCommand("whoami");
    string os      = runCommand("uname -s") + " (kernel " + runCommand("uname -r") + ")";
    string dateStr = runCommand("date '+%Y-%m-%d %H:%M:%S'");
    string cpu     = runCommand(R"CMD(lscpu | grep 'Model name' | sed 's/Model name:[ \t]*//')CMD");
    string cores   = runCommand("nproc");
    string mem     = runCommand(R"CMD(free -h | awk '/^Mem:/ {print $3 " used of " $2}')CMD");
    string disk    = runCommand(R"CMD(df -h . | awk 'NR==2 {print $3 " used of " $2 " (" $5 ")"}')CMD");
    string up      = runCommand("uptime -p");

    cout << "Username:         " << user    << "\n";
    cout << "Operating System: " << os      << "\n";
    cout << "Date and Time:    " << dateStr << "\n";
    cout << "CPU Information:  " << cpu << " (" << cores << " cores)\n";
    cout << "Memory Usage:     " << mem     << "\n";
    cout << "Disk Usage:       " << disk    << "\n";
    cout << "System Uptime:    " << up      << "\n";

    cout << "\nSystem information displayed successfully!\n";
    logOperation("Displayed system information");
    pressEnter();
}

//  MODULE 2: PROCESS MONITORING AND MANAGEMENT

bool isSafeProcName(const string &n) {
    if (n.empty() || n.size() > 64 || n[0] == '-') return false;
    for (char c : n)
        if (!(isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '+'))
            return false;
    return true;
}

// MODULE 2: PROCESS MONITORING
void displayProcesses() {
    cout << "\n" << runCommand("ps -eo pid,ppid,user,stat,comm --sort=-pcpu | head -n 21") << "\n";
    cout << "\n(Top 20 by CPU usage. Total running processes: "
         << runCommand("ps -e --no-headers | wc -l") << ")\n";
    logOperation("Displayed running processes");
}

void searchProcess() {
    string name = readLine("Enter process name: ");
    if (!isSafeProcName(name)) {
        cout << "Invalid process name! Use letters, digits, '.', '_', '-' or '+' only.\n";
        return;
    }
    string out = runCommand("pgrep -l " + name);
    if (out == "Unavailable") {
        cout << "Process not found: " << name << "\n";
        logOperation("Process search '" + name + "': not found");
        return;
    }
    cout << "Process Found!\n";
    stringstream ss(out);
    string line;
    while (getline(ss, line)) {
        istringstream ls(line);
        string pidStr, pname;
        ls >> pidStr >> pname;
        cout << "Process ID: " << pidStr << "   (" << pname << ")\n";
    }
    logOperation("Process search '" + name + "': found");
}

void terminateProcess() {
    int pid = 0;
    if (!readInt("Enter PID to terminate: ", pid) || pid <= 0) {
        cout << "Invalid PID! Enter a positive number.\n";
        return;
    }

    if (pid == 1 || pid == getpid() || pid == getppid()) {
        cout << "Refused: PID " << pid << " is the system init, this toolkit, or its parent shell.\n";
        return;
    }

    if (kill(pid, 0) != 0) {
        if (errno == ESRCH)
            cout << "Error: process " << pid << " does not exist.\n";
        else if (errno == EPERM)
            cout << "Error: permission denied. Cannot terminate process " << pid << ".\n";
        else
            cout << "Error: " << strerror(errno) << "\n";
        logOperation("Terminate PID " + to_string(pid) + ": failed");
        return;
    }
    if (!confirm("Terminate process " + to_string(pid) + "?")) {
        cout << "Cancelled.\n";
        return;
    }
    if (kill(pid, SIGTERM) != 0) {
        cout << "Error: could not terminate process " << pid << ": " << strerror(errno) << "\n";
        logOperation("Terminate PID " + to_string(pid) + ": failed");
        return;
    }
    cout << "SIGTERM sent to process " << pid << ".\n";
    sleep(1);
    if (kill(pid, 0) == 0) {
        cout << "Process " << pid << " is still running.\n";
        if (confirm("Force kill with SIGKILL?")) {
            if (kill(pid, SIGKILL) == 0) cout << "SIGKILL sent. Process terminated.\n";
            else cout << "Error: " << strerror(errno) << "\n";
        }
    } else {
        cout << "Process " << pid << " terminated successfully!\n";
    }
    logOperation("Terminate PID " + to_string(pid) + ": signal sent");
}

void processMonitoring() {
    cout << "\n-------- PROCESS MONITORING --------\n"
         << "1. Display Running Processes\n"
         << "2. Search for a Process\n"
         << "3. Terminate a Process\n";
    int c;
    if (!readInt("Enter choice: ", c)) { cout << "Invalid input. Returning to main menu.\n"; return; }
    switch (c) {
        case 1: displayProcesses(); break;
        case 2: searchProcess(); break;
        case 3: terminateProcess(); break;
        default: cout << "Invalid choice. Returning to main menu.\n";
    }
}

// MODULE 3: FILE AND DIRECTORY MANAGEMENT
void showFileInfo(const string &name) {
    struct stat st;
    if (stat(name.c_str(), &st) != 0) {
        cout << "Error: cannot read '" << name << "': " << strerror(errno) << "\n";
        return;
    }
    string type = S_ISREG(st.st_mode) ? "regular file"
                : S_ISDIR(st.st_mode) ? "directory" : "other";
    cout << "\n--- File Information ---\n";
    cout << "Name:          " << name << "\n";
    cout << "Type:          " << type << "\n";
    cout << "Size:          " << static_cast<long long>(st.st_size) << " bytes\n";
    cout << "Permissions:   " << octalPerm(st.st_mode) << " (" << permString(st.st_mode) << ")\n";
    cout << "Owner UID/GID: " << st.st_uid << "/" << st.st_gid << "\n";
    cout << "Hard links:    " << st.st_nlink << "\n";
    cout << "Inode:         " << st.st_ino << "\n";
    cout << "Last modified: " << formatTime(st.st_mtime) << "\n";
}

void createFile() {
    string name = readLine("Enter file name: ");
    if (!validatePath(name)) return;

    int fd = open(name.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) {
        if (errno == EEXIST) cout << "Error: a file named '" << name << "' already exists!\n";
        else cout << "Error: could not create file: " << strerror(errno) << "\n";
        logOperation("Create file '" + name + "': failed");
        return;
    }
    close(fd);
    cout << "File created successfully!\n";
    logOperation("Created file '" + name + "'");
}

void createDirectory() {
    string name = readLine("Enter directory name: ");
    if (!validatePath(name)) return;
    if (mkdir(name.c_str(), 0755) != 0) {
        if (errno == EEXIST) cout << "Error: '" << name << "' already exists!\n";
        else cout << "Error: could not create directory: " << strerror(errno) << "\n";
        logOperation("Create directory '" + name + "': failed");
        return;
    }
    cout << "Directory created successfully!\n";
    logOperation("Created directory '" + name + "'");
}

void copyFileMenu() {
    string src = readLine("Enter source file name: ");
    if (!validatePath(src)) return;
    string dst = readLine("Enter destination file name: ");
    if (!validatePath(dst)) return;

    struct stat st;
    if (stat(src.c_str(), &st) != 0) { cout << "Error: source file '" << src << "' does not exist!\n"; return; }
    if (!S_ISREG(st.st_mode))        { cout << "Error: '" << src << "' is not a regular file.\n"; return; }
    if (pathExists(dst))             { cout << "Error: destination '" << dst << "' already exists (duplicate name)!\n"; return; }

    if (copyFile(src, dst)) {
        cout << "File copied successfully!\n";
        logOperation("Copied '" + src + "' to '" + dst + "'");
    } else {
        cout << "Error: copy failed: " << strerror(errno) << "\n";
        logOperation("Copy '" + src + "' failed");
    }
}

void renameFile() {
    string oldN = readLine("Enter current name: ");
    if (!validatePath(oldN)) return;
    string newN = readLine("Enter new name: ");
    if (!validatePath(newN)) return;

    if (!pathExists(oldN)) { cout << "Error: '" << oldN << "' does not exist!\n"; return; }
    if (pathExists(newN))  { cout << "Error: '" << newN << "' already exists (duplicate name)!\n"; return; }

    if (rename(oldN.c_str(), newN.c_str()) == 0) {
        cout << "File renamed/moved successfully!\n";
        logOperation("Renamed '" + oldN + "' to '" + newN + "'");
    } else {
        cout << "Error: " << strerror(errno) << "\n";
    }
}

void deleteFile() {
    string name = readLine("Enter file name to delete: ");
    if (!validatePath(name)) return;
    struct stat st;
    if (lstat(name.c_str(), &st) != 0) { cout << "Error: '" << name << "' does not exist!\n"; return; }
    if (!confirm("Delete '" + name + "'?")) { cout << "Cancelled.\n"; return; }

    int r = S_ISDIR(st.st_mode) ? rmdir(name.c_str()) : unlink(name.c_str());
    if (r == 0) {
        cout << "Deleted successfully!\n";
        logOperation("Deleted '" + name + "'");
    } else if (errno == ENOTEMPTY) {
        cout << "Error: directory is not empty.\n";
    } else {
        cout << "Error: " << strerror(errno) << "\n";
    }
}

void listFiles() {
    string dir = readLine("Enter directory (press Enter for current): ");
    if (dir.empty()) dir = ".";
    if (!validatePath(dir)) return;

    DIR *d = opendir(dir.c_str());
    if (!d) { cout << "Error: cannot open '" << dir << "': " << strerror(errno) << "\n"; return; }

    struct dirent *entry;
    int count = 0;
    cout << "\nContents of '" << dir << "':\n";

    while ((entry = readdir(d)) != nullptr) {
        string name = entry->d_name;
        if (name == "." || name == "..") continue;

        struct stat st;
        string fullName = (dir == ".") ? name : dir + "/" + name;
        if (lstat(fullName.c_str(), &st) != 0) continue;

        cout << permString(st.st_mode) << "  "
             << setw(10) << static_cast<long long>(st.st_size)
             << "  " << name;
        if (S_ISDIR(st.st_mode)) cout << "/";
        cout << "\n";
        count++;
    }

    closedir(d);
    cout << "Total items: " << count << "\n";
    logOperation("Listed directory '" + dir + "'");
}

void fileManagement() {
    cout << "\n-------- FILE MANAGEMENT --------\n"
         << "1. Create File\n2. Create Directory\n3. Copy File\n"
         << "4. Rename / Move File\n5. Delete File\n6. List Files\n"
         << "7. Display File Information\n";
    int c;
    if (!readInt("Enter choice: ", c)) { cout << "Invalid input. Returning to main menu.\n"; return; }
    switch (c) {
        case 1: createFile(); break;
        case 2: createDirectory(); break;
        case 3: copyFileMenu(); break;
        case 4: renameFile(); break;
        case 5: deleteFile(); break;
        case 6: listFiles(); break;
        case 7: {
            string n = readLine("Enter file name: ");
            if (validatePath(n)) { showFileInfo(n); logOperation("Displayed info of '" + n + "'"); }
            break;
        }
        default: cout << "Invalid choice. Returning to main menu.\n";
    }
}

int countEntries(const string &dir) {
    DIR *d = opendir(dir.c_str());
    if (!d) return -1;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != nullptr) {
        string s = e->d_name;
        if (s != "." && s != "..") n++;
    }
    closedir(d);
    return n;
}

// MODULE 4: PROCESS CREATION USING fork()
void processCreation() {
    cout << "\n-------- PROCESS CREATION --------\n";
    cout << "Creating child processes...\n";
    cout << "Parent PID: " << getpid() << endl;

    for (int i = 1; i <= 2; i++) {
        cout.flush();
        pid_t pid = fork();

        if (pid < 0) {
            cout << "Error: fork() failed: " << strerror(errno) << "\n";
            return;
        }

        if (pid == 0) {

            sleep(1);
            ostringstream m;
            m << "Child " << i << " PID: " << getpid() << " (Parent PID: " << getppid() << ")\n";
            if (i == 1) {
                long sum = 0;
                for (int k = 1; k <= 100; k++) sum += k;
                m << "Child 1 task: sum of 1..100 = " << sum << "\n";
            } else {
                long f = 1;
                for (int k = 2; k <= 10; k++) f *= k;
                m << "Child 2 task: 10! = " << f << "\n";
            }
            m << "Child " << i << ": Task completed.\n";
            cout << m.str() << flush;
            exit(0);
        }

        cout << "Parent: created Child " << i << " (PID " << pid << ")" << endl;
        cout << "Parent task: current directory contains " << countEntries(".") << " item(s)." << endl;
        int status = 0;
        if (waitpid(pid, &status, 0) < 0)
            cout << "Error: waitpid() failed: " << strerror(errno) << "\n";
        else if (WIFEXITED(status))
            cout << "Parent: Child " << i << " finished with exit status " << WEXITSTATUS(status) << ".\n";
    }
    cout << "Parent: Both child processes completed.\n";
    logOperation("Process creation demo (2 children) completed");
    pressEnter();
}

//  MODULE 5: PROCESS EXECUTION USING exec()

// MODULE 5: PROCESS EXECUTION USING exec()
void processExecution() {
    cout << "\n-------- PROCESS EXECUTION --------\n";
    cout << "Before exec() call\n";
    cout << "Executing another program...\n" << flush;

    pid_t pid = fork();
    if (pid < 0) { cout << "Error: fork() failed: " << strerror(errno) << "\n"; return; }

    if (pid == 0) {
        execlp("echo", "echo", "Hello from the executed program!", (char *)nullptr);

        cout << "(If you can read this line, exec() FAILED)\n";
        perror("exec failed");
        exit(1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    cout << "Execution completed.\n";

    cout << "\n--- Demo: code after a successful exec() ---\n" << flush;
    pid = fork();
    if (pid < 0) { cout << "Error: fork() failed: " << strerror(errno) << "\n"; return; }
    if (pid == 0) {
        cout << "Child: about to call exec() to run 'date'..." << endl;
        execlp("date", "date", (char *)nullptr);
        cout << "Child: THIS LINE IS AFTER exec() AND NEVER RUNS ON SUCCESS.\n";
        exit(1);
    }
    waitpid(pid, &status, 0);
    cout << "Notice: the line placed after exec() in the child was NOT printed.\n";
    cout << "Reason: exec() replaces the process image (code, data, stack, heap) with the\n"
            "new program. The old code, including the statements after exec(), no longer\n"
            "exists, so exec() never returns on success. It returns (-1) only on failure.\n";

    cout << "\n--- Demo: exec() failure ---\n" << flush;
    pid = fork();
    if (pid < 0) { cout << "Error: fork() failed: " << strerror(errno) << "\n"; return; }
    if (pid == 0) {
        cout << "Child: trying to exec a program that does not exist..." << endl;
        execlp("no_such_program_xyz", "no_such_program_xyz", (char *)nullptr);
        cout << "Child: exec() failed: " << strerror(errno) << endl;
        exit(1);
    }
    waitpid(pid, &status, 0);
    if (WIFEXITED(status) && WEXITSTATUS(status) != 0)
        cout << "Parent: the child reported that exec() failed (exit status "
             << WEXITSTATUS(status) << "). Failure handled.\n";

    logOperation("Process execution (exec) demo completed");
    pressEnter();
}

//  MODULE 6: PROCESS TERMINATION AND SYNCHRONIZATION

// MODULE 6: PROCESS TERMINATION AND SYNCHRONIZATION
void demoNormalTermination() {
    cout << "\n--- Demo 1: exit(0) and wait() ---\n";
    cout << "Parent: Waiting for child..." << endl;
    pid_t pid = fork();
    if (pid < 0) { cout << "Error: fork() failed: " << strerror(errno) << "\n"; return; }
    if (pid == 0) {
        cout << "Child: Performing task..." << endl;
        sleep(1);
        cout << "Child: Task completed." << endl;
        cout << "Child: Terminating." << endl;
        exit(0);
    }
    int status = 0;
    pid_t done = wait(&status);
    if (done < 0) { cout << "Error: wait() failed: " << strerror(errno) << "\n"; return; }
    cout << "Parent: Child process finished." << endl;
    reportStatus(done, status);

    cout << "\n--- Demo 2: exit(1) and waitpid() ---\n";
    cout << "Parent: Waiting for child..." << endl;
    pid = fork();
    if (pid < 0) { cout << "Error: fork() failed: " << strerror(errno) << "\n"; return; }
    if (pid == 0) {
        cout << "Child: Performing task..." << endl;
        sleep(1);
        cout << "Child: An error occurred. Terminating with failure." << endl;
        exit(1);
    }
    if (waitpid(pid, &status, 0) < 0) {
        cout << "Error: waitpid() failed: " << strerror(errno) << "\n";
        return;
    }
    cout << "Parent: Child process finished." << endl;
    reportStatus(pid, status);
    logOperation("Normal termination demo (exit/wait/waitpid)");
}

void demoOrphan() {
    cout << "\n--- Orphan Process Demo ---\n" << flush;
    pid_t mid = fork();
    if (mid < 0) { cout << "Error: fork() failed: " << strerror(errno) << "\n"; return; }

    if (mid == 0) {

        pid_t gc = fork();
        if (gc < 0) exit(1);
        if (gc == 0) {
            cout << "Orphan-to-be: my PID = " << getpid() << ", my parent PID = " << getppid() << endl;
            sleep(3);
            cout << "Orphan: parent has died. My parent PID is now " << getppid()
                 << " (adopted by init/systemd)." << endl;
            exit(0);
        }
        cout << "Parent (PID " << getpid() << "): exiting BEFORE my child finishes..." << endl;
        sleep(1);
        exit(0);
    }
    waitpid(mid, nullptr, 0);
    cout << "Toolkit: waiting for the orphan to finish..." << endl;
    sleep(4);
    cout << "Orphan demo finished. The orphan was adopted and cleaned up by the system.\n";
    logOperation("Orphan process demo");
}

void demoZombie() {
    cout << "\n--- Zombie Process Demo ---\n" << flush;
    pid_t pid = fork();
    if (pid < 0) { cout << "Error: fork() failed: " << strerror(errno) << "\n"; return; }
    if (pid == 0) {
        cout << "Child (PID " << getpid() << "): finished my task, exiting now." << endl;
        exit(0);
    }
    cout << "Parent: NOT calling wait() yet..." << endl;
    sleep(1);
    cout << "\nProcess table entry for the child (look for state 'Z' = zombie):\n";
    cout << runCommand("ps -o pid,ppid,stat,comm -p " + to_string(pid)) << "\n";

    cout << "\nParent: now calling waitpid() to reap the zombie...\n";
    int status = 0;
    waitpid(pid, &status, 0);
    string after = runCommand("ps -o pid,stat,comm --no-headers -p " + to_string(pid));
    if (after == "Unavailable")
        cout << "Zombie removed: PID " << pid << " is no longer in the process table.\n";
    else
        cout << after << "\n";
    logOperation("Zombie process demo");
}

void explainTermination() {
    cout << "\n--- Normal vs Orphan vs Zombie ---\n"
         << "NORMAL TERMINATION:\n"
         << "  The child finishes and calls exit(). The parent calls wait()/waitpid(), reads\n"
         << "  the exit status and the kernel frees the child's entry completely.\n\n"
         << "ORPHAN PROCESS:\n"
         << "  The PARENT terminates while the child is still running. The child keeps\n"
         << "  running and is adopted by init/systemd (PID 1), which reaps it when it ends.\n\n"
         << "ZOMBIE PROCESS:\n"
         << "  The CHILD terminates but the parent has not called wait()/waitpid(). The child\n"
         << "  uses no CPU or memory, but its process-table entry (PID + exit status)\n"
         << "  remains in state 'Z' until the parent collects it or the parent exits.\n";
}

void processTermination() {
    cout << "\n-------- PROCESS SYNCHRONIZATION --------\n"
         << "1. Normal Termination (exit, wait, waitpid, exit status)\n"
         << "2. Orphan Process Demo\n"
         << "3. Zombie Process Demo\n"
         << "4. Explain Normal vs Orphan vs Zombie\n";
    int c;
    if (!readInt("Enter choice: ", c)) { cout << "Invalid input. Returning to main menu.\n"; return; }
    switch (c) {
        case 1: demoNormalTermination(); break;
        case 2: demoOrphan(); break;
        case 3: demoZombie(); break;
        case 4: explainTermination(); break;
        default: cout << "Invalid choice. Returning to main menu.\n";
    }
}

// MODULE 7: FILE PERMISSIONS
void viewPermissions() {
    string name = readLine("Enter file name: ");
    if (!validatePath(name)) return;
    struct stat st;
    if (stat(name.c_str(), &st) != 0) {
        cout << "Error: cannot access '" << name << "': " << strerror(errno) << "\n";
        return;
    }
    cout << "Current Permissions: " << octalPerm(st.st_mode) << " (" << permString(st.st_mode) << ")\n";
    logOperation("Viewed permissions of '" + name + "'");
}

bool isOctalString(const string &s) {
    if (s.size() != 3) return false;
    for (char c : s) if (c < '0' || c > '7') return false;
    return true;
}

void changePermissions() {
    string name = readLine("Enter file name: ");
    if (!validatePath(name)) return;
    struct stat st;
    if (stat(name.c_str(), &st) != 0) {
        cout << "Error: cannot access '" << name << "': " << strerror(errno) << "\n";
        return;
    }
    cout << "Current Permissions: " << octalPerm(st.st_mode) << " (" << permString(st.st_mode) << ")\n";

    string np = readLine("Enter new permissions (e.g. 755, 644, 700): ");
    if (!isOctalString(np)) {
        cout << "Invalid permissions! Enter exactly three octal digits (0-7), e.g. 644.\n";
        return;
    }
    mode_t mode = static_cast<mode_t>(strtol(np.c_str(), nullptr, 8));
    if (chmod(name.c_str(), mode) != 0) {
        cout << "Error: permission change failed: " << strerror(errno) << "\n";
        logOperation("chmod " + np + " '" + name + "': failed");
        return;
    }
    cout << "Permissions updated successfully!\n";
    if (stat(name.c_str(), &st) == 0)
        cout << "New Permissions: " << octalPerm(st.st_mode) << " (" << permString(st.st_mode) << ")\n";
    logOperation("chmod " + np + " '" + name + "'");
}

void explainPermissions() {
    cout << "\n--- Linux File Permissions ---\n"
         << "r (read    = 4): view the file contents / list a directory\n"
         << "w (write   = 2): modify the file / create or delete files in a directory\n"
         << "x (execute = 1): run the file as a program / enter (cd into) a directory\n\n"
         << "Three digits = owner, group, others. Each digit is the SUM of its permissions.\n"
         << "  755 = rwxr-xr-x : owner full access; group and others read + execute\n"
         << "  644 = rw-r--r-- : owner read + write; group and others read only\n"
         << "  700 = rwx------ : owner full access; nobody else has any access\n";
}

void filePermissions() {
    cout << "\n-------- FILE PERMISSIONS --------\n"
         << "1. View Permissions\n"
         << "2. Change Permissions\n"
         << "3. Explain Read / Write / Execute\n";
    int c;
    if (!readInt("Enter choice: ", c)) { cout << "Invalid input. Returning to main menu.\n"; return; }
    switch (c) {
        case 1: viewPermissions(); break;
        case 2: changePermissions(); break;
        case 3: explainPermissions(); break;
        default: cout << "Invalid choice. Returning to main menu.\n";
    }
}

bool backupFile(const string &src, string &backupPath) {
    struct stat st;
    if (stat(src.c_str(), &st) != 0) {
        cout << "Error: '" << src << "' does not exist!\n";
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        cout << "Error: '" << src << "' is not a regular file.\n";
        return false;
    }
    if (!makeDirIfMissing(BACKUP_DIR)) return false;
    size_t slash = src.find_last_of('/');
    string base = (slash == string::npos) ? src : src.substr(slash + 1);
    backupPath = BACKUP_DIR + "/" + base + "_" + currentTimestamp("%Y%m%d_%H%M%S") + ".bak";
    if (!copyFile(src, backupPath)) {
        cout << "Error: backup of '" << src << "' failed: " << strerror(errno) << "\n";
        return false;
    }
    return true;
}

// ADDITIONAL FEATURES
void automaticBackup() {
    cout << "\nEnter the files to back up (one per line, empty line to finish).\n";
    int ok = 0, fail = 0;
    while (true) {
        string f = readLine("File to back up: ");
        if (f.empty()) break;
        if (!validatePath(f)) { fail++; continue; }
        string dst;
        if (backupFile(f, dst)) {
            cout << "Backed up '" << f << "' -> " << dst << "\n";
            logOperation("Backed up '" + f + "' to '" + dst + "'");
            ok++;
        } else {
            fail++;
        }
    }
    cout << "Backup finished: " << ok << " succeeded, " << fail << " failed.\n";
}

void viewExecutionLog() {
    while (true) {
        cout << "\n-------- EXECUTION LOG --------\n"
             << "1. View Log\n2. Clear Log\n3. Back\n";
        int c;
        if (!readInt("Enter choice: ", c)) { cout << "Invalid input!\n"; continue; }
        if (c == 1) {
            ifstream in(LOG_FILE);
            if (!in) { cout << "The log is empty (no operations recorded yet).\n"; continue; }
            string line;
            int n = 0;
            while (getline(in, line)) { cout << line << "\n"; n++; }
            cout << "(" << n << " entries)\n";
        } else if (c == 2) {
            if (confirm("Clear the whole log?")) {
                if (remove(LOG_FILE.c_str()) == 0 || errno == ENOENT) cout << "Log cleared.\n";
                else cout << "Error: " << strerror(errno) << "\n";
            }
        } else if (c == 3) {
            return;
        } else {
            cout << "Invalid choice!\n";
        }
    }
}

// INTEGRATION CHALLENGE
void integrationChallenge() {
    const string dir  = "StudentRecords";
    const string file = dir + "/student.txt";

    cout << "\n-------- INTEGRATION CHALLENGE --------\n";
    cout << "Student File Processing System\n\n";

    cout << "Step 1: Creating directory '" << dir << "'...\n";
    if (mkdir(dir.c_str(), 0755) == 0) cout << "  Directory created successfully!\n";
    else if (errno == EEXIST)          cout << "  Directory already exists, continuing.\n";
    else { cout << "  Error: " << strerror(errno) << "\n"; return; }

    cout << "Step 2: Creating file '" << file << "'...\n";
    if (pathExists(file) && !confirm("The student file already exists. Replace it")) {
        cout << "Cancelled.\n";
        return;
    }
    {
        ofstream out(file);
        if (!out) { cout << "  Error: could not create file: " << strerror(errno) << "\n"; return; }
        out << "Student Record\nCreated: " << currentTimestamp() << "\n";
    }
    cout << "  File created successfully!\n";

    cout << "Step 3: Setting permission 644...\n";
    if (chmod(file.c_str(), 0644) != 0) { cout << "  Error: " << strerror(errno) << "\n"; return; }
    struct stat st;
    if (stat(file.c_str(), &st) == 0) cout << "  Permissions are now " << octalPerm(st.st_mode) << "\n";

    cout << "Step 4: Creating a child process with fork()...\n" << flush;
    pid_t pid = fork();
    if (pid < 0) { cout << "  Error: fork() failed: " << strerror(errno) << "\n"; return; }
    if (pid == 0) {
        cout << "Step 5: Child (PID " << getpid() << ") executing 'ls -l " << file << "' with exec()...\n" << flush;
        execlp("ls", "ls", "-l", file.c_str(), (char *)nullptr);
        cout << "  Error: exec() failed: " << strerror(errno) << endl;
        exit(1);
    }

    cout << "Step 6: Parent (PID " << getpid() << ") waiting for child " << pid << "...\n" << flush;
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) { cout << "  Error: waitpid() failed: " << strerror(errno) << "\n"; return; }

    cout << "Step 7: Final process status:\n  ";
    reportStatus(pid, status);

    cout << "Step 8: Creating a backup of the student file...\n";
    string bpath;
    if (backupFile(file, bpath)) cout << "  Backup created successfully: " << bpath << "\n";
    else return;

    cout << "\nIntegration challenge completed successfully!\n";
    logOperation("Integration challenge completed");
}

void advancedFeatures() {
    while (true) {
        cout << "\n-------- ADVANCED FEATURES --------\n"
             << "1. Automatic Backup (Additional Challenge)\n"
             << "2. Execution Log (Additional Challenge)\n"
             << "3. Integration Challenge (Student File Processing)\n"
             << "4. Back to Main Menu\n";
        int c;
        if (!readInt("Enter choice: ", c)) {
            cout << "Invalid input! Enter a number from 1 to 4.\n";
            continue;
        }
        switch (c) {
            case 1: automaticBackup(); return;
            case 2: viewExecutionLog(); return;
            case 3: integrationChallenge(); return;
            case 4: return;
            default: cout << "Invalid choice! Enter a number from 1 to 4.\n";
        }
    }
}

// MAIN MENU
void showMainMenu() {
    cout << "\n========================================\n"
         << " LINUX SYSTEM ADMINISTRATION TOOLKIT\n"
         << "========================================\n"
         << "1. System Information\n"
         << "2. Process Monitoring\n"
         << "3. File and Directory Management\n"
         << "4. Process Creation (fork)\n"
         << "5. Process Execution (exec)\n"
         << "6. Process Termination and Synchronization\n"
         << "7. File Permissions Management\n"
         << "8. Advanced Features\n"
         << "9. Exit\n";
}

int main() {
    logOperation("Toolkit started");
    while (true) {
        showMainMenu();
        int choice = 0;
        if (!readInt("Enter your choice: ", choice)) {
            cout << "Invalid input! Please enter a number between 1 and 9.\n";
            continue;
        }
        switch (choice) {
            case 1: systemInformation();  break;
            case 2: processMonitoring();  break;
            case 3: fileManagement();     break;
            case 4: processCreation();    break;
            case 5: processExecution();   break;
            case 6: processTermination(); break;
            case 7: filePermissions();    break;
            case 8: advancedFeatures();   break;
            case 9:
                logOperation("Toolkit exited");
                cout << "Exiting toolkit. Goodbye!\n";
                return 0;
            default:
                cout << "Invalid choice! Please enter a number between 1 and 9.\n";
        }
    }
}
