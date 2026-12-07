#include<bits/stdc++.h>
using namespace std;

const int BLOCK_SIZE = 4096;
const int TOTAL_BLOCKS = 64;
const int INODE_SIZE = 256;
const int INODE_BLOCKS = 5;
const int MAX_INODES = INODE_BLOCKS * BLOCK_SIZE / INODE_SIZE;   // 80

const int INODE_BITMAP_BLOCK = 1; // 1 Block    
const int DATA_BITMAP_BLOCK = 2; // 1 Block
const int INODE_START = 3; // 5 Inode blocks
const int DATA_START = 8;
const int DATA_BLOCKS = TOTAL_BLOCKS - DATA_START;               // 56 (max File size)

const int NUM_DIRECT = 12;
const int NAME_LEN = 28;            // 27 characters + '\0'
const int MAGIC = 0x4D594653;       // "MYFS"

const int T_FREE = 0, T_FILE = 1, T_DIR = 2;

struct SuperBlock {
    int magic;
    int blockSize;
    int totalBlocks;
    int inodeCount;
    int dataBlocks;
    int inodeStart;
    int dataStart;
};

struct Inode {                      // 256 bytes
    int type;
    int size;
    int direct[NUM_DIRECT];         // block numbers, 0 = not used
    long long modified;
    char pad[192];
};

struct DirEntry {                   // 32 bytes
    int inum;
    char name[NAME_LEN];
};

static_assert(sizeof(Inode) == INODE_SIZE, "inode must be 256 bytes");
static_assert(sizeof(DirEntry) == 32, "dir entry must be 32 bytes");

fstream disk;
string diskName = "disk.img";
SuperBlock sb;
unsigned char inodeMap[BLOCK_SIZE];
unsigned char dataMap[BLOCK_SIZE];

// ---------------------------------------------------------------- raw block io

void readBlock(int n, void* buf) {
    disk.seekg((long long)n * BLOCK_SIZE);
    disk.read((char*)buf, BLOCK_SIZE);
    if (!disk) throw runtime_error("disk read failed");
}

void writeBlock(int n, const void* buf) {
    disk.seekp((long long)n * BLOCK_SIZE);
    disk.write((const char*)buf, BLOCK_SIZE);
    disk.flush();
    if(!disk) throw runtime_error("disk write failed");
}

// ---------------------------------------------------------------- bitmaps

bool getBit(unsigned char* map, int i) {
    return (map[i / 8] >> (i % 8)) & 1;
}

void setBit(unsigned char* map, int i, bool value) {
    if (value) map[i / 8] |= (1 << (i % 8));
    else map[i / 8] &= ~(1 << (i % 8));
}

void saveBitmaps() {
    writeBlock(INODE_BITMAP_BLOCK, inodeMap);
    writeBlock(DATA_BITMAP_BLOCK, dataMap);
}

int allocInode() {
    for (int i = 0; i < MAX_INODES; i++) {
        if (!getBit(inodeMap, i)) {
            setBit(inodeMap, i, 1);
            return i;
        }
    }
    return -1;
}

int allocBlock() {
    for (int i = 0; i < DATA_BLOCKS; i++) {
        if (!getBit(dataMap, i)) {
            setBit(dataMap, i, 1);
            return DATA_START + i;      // absolute block number
        }
    }
    return -1;
}

void freeBlock(int b) {
    setBit(dataMap, b - DATA_START, 0);
}

int freeDataBlocks() {
    int cnt = 0;
    for (int i = 0; i < DATA_BLOCKS; i++)
        if (!getBit(dataMap, i)) cnt++;
    return cnt;
}

int usedInodes() {
    int cnt = 0;
    for (int i = 0; i < MAX_INODES; i++)
        if (getBit(inodeMap, i)) cnt++;
    return cnt;
}

// ---------------------------------------------------------------- inodes

int inodeBlock(int inum)  { return INODE_START + (inum * INODE_SIZE) / BLOCK_SIZE; }
int inodeOffset(int inum) { return (inum * INODE_SIZE) % BLOCK_SIZE; }

void readInode(int inum, Inode& ino) {
    char buf[BLOCK_SIZE];
    readBlock(inodeBlock(inum), buf);
    memcpy(&ino, buf + inodeOffset(inum), INODE_SIZE);
}

void writeInode(int inum, const Inode& ino) {
    char buf[BLOCK_SIZE];
    readBlock(inodeBlock(inum), buf);                    // read block
    memcpy(buf + inodeOffset(inum), &ino, INODE_SIZE);   // change inod
    writeBlock(inodeBlock(inum), buf);                   //  write back
}

// ---------------------------------------------------------------- file data

string readData(int inum) {
    Inode ino;
    readInode(inum, ino);
    string out;
    char buf[BLOCK_SIZE];
    int left = ino.size;
    for (int i = 0; i < NUM_DIRECT && left > 0; i++) {
        readBlock(ino.direct[i], buf);
        int n = min(left, BLOCK_SIZE);
        out.append(buf, n);
        left -= n;
    }
    return out;
}

// replaces the content of the file
void writeData(int inum, const string& data) {
    Inode ino;
    readInode(inum, ino);

    int oldBlocks = (ino.size + BLOCK_SIZE - 1) / BLOCK_SIZE;
    int need = (data.size() + BLOCK_SIZE - 1) / BLOCK_SIZE;

    if (need > NUM_DIRECT)
        throw runtime_error("file too big (max " + to_string(NUM_DIRECT * BLOCK_SIZE) + " bytes)");
    if (need > freeDataBlocks() + oldBlocks)
        throw runtime_error("not enough free space on the disk");

    for (int i = 0; i < oldBlocks; i++) freeBlock(ino.direct[i]);
    for (int i = 0; i < NUM_DIRECT; i++) ino.direct[i] = 0;

    for (int i = 0; i < need; i++) {
        int b = allocBlock();
        ino.direct[i] = b;
        char buf[BLOCK_SIZE];
        memset(buf, 0, BLOCK_SIZE);
        int n = min((int)data.size() - i * BLOCK_SIZE, BLOCK_SIZE);
        memcpy(buf, data.data() + i * BLOCK_SIZE, n);
        writeBlock(b, buf);
    }

    ino.size = data.size();
    ino.modified = time(0);
    writeInode(inum, ino);
    saveBitmaps();
}

// ------------------------------------------------------- directory (inode 0)

vector<DirEntry> loadDir() {
    string raw = readData(0);
    vector<DirEntry> d(raw.size() / sizeof(DirEntry));
    if (!raw.empty()) memcpy(d.data(), raw.data(), d.size() * sizeof(DirEntry));
    return d;
}

void saveDir(const vector<DirEntry>& d) {
    string raw;
    if (!d.empty())
        raw.assign((const char*)d.data(), d.size() * sizeof(DirEntry));

    writeData(0, raw);
}

int findInDir(const vector<DirEntry>& d, const string& name) {
    for (int i = 0; i < (int)d.size(); i++)
        if (name == d[i].name) return i;
    return -1;
}

// ----------------------------------------------------------- disk setup

void formatDisk() {
    // start with a disk full of zeros
    disk.close();
    disk.clear();
    {
        ofstream out(diskName, ios::binary | ios::trunc);
        char zero[BLOCK_SIZE];
        memset(zero, 0, BLOCK_SIZE);

        for (int i = 0; i < TOTAL_BLOCKS; i++) out.write(zero, BLOCK_SIZE);
    }
    
    disk.open(diskName, ios::in | ios::out | ios::binary);
    if (!disk) throw runtime_error("cannot open " + diskName);

    sb = {MAGIC, BLOCK_SIZE, TOTAL_BLOCKS, MAX_INODES, DATA_BLOCKS, INODE_START, DATA_START};
    char buf[BLOCK_SIZE];
    memset(buf, 0, BLOCK_SIZE);
    memcpy(buf, &sb, sizeof(sb));
    writeBlock(0, buf);

    memset(inodeMap, 0, BLOCK_SIZE);
    memset(dataMap, 0, BLOCK_SIZE);
    setBit(inodeMap, 0, 1);              // inode 0 = root directory --------------------------------------------DT---

    Inode root;
    memset(&root, 0, sizeof(root));
    root.type = T_DIR;
    root.modified = time(0);
    writeInode(0, root);
    saveBitmaps();
}

bool loadDisk() {
    char buf[BLOCK_SIZE];
    try {
        readBlock(0, buf);
    } catch (exception&) {
        return false;        // file too small to be a disk
    }
    memcpy(&sb, buf, sizeof(sb));
    if (sb.magic != MAGIC || sb.blockSize != BLOCK_SIZE || sb.totalBlocks != TOTAL_BLOCKS) return false;
    readBlock(INODE_BITMAP_BLOCK, inodeMap);
    readBlock(DATA_BITMAP_BLOCK, dataMap);
    return true;
}

// ---------------------------------------------------------------- file operations

void checkName(const string& name) {
    if (name.empty()) throw runtime_error("file name missing");
    if (name.size() >= NAME_LEN) throw runtime_error("file name too long (max 27 characters)");
    if (name.find('/') != string::npos) throw runtime_error("file name cannot contain '/'");
}

void createFile(const string& name) {
    checkName(name);
    vector<DirEntry> d = loadDir();
    if (findInDir(d, name) >= 0) throw runtime_error(name + " already exists");

    int inum = allocInode();
    if (inum < 0) throw runtime_error("no free inodes left");
    
    Inode ino;
    memset(&ino, 0, sizeof(ino));
    ino.type = T_FILE;
    ino.modified = time(0);
    writeInode(inum, ino);

    DirEntry e;
    memset(&e, 0, sizeof(e));
    e.inum = inum;
    strncpy(e.name, name.c_str(), NAME_LEN - 1);
    d.push_back(e);

    try {
        saveDir(d);
    } catch (exception&) {
        setBit(inodeMap, inum, 0);       // undo
        throw;
    }
    saveBitmaps();
}

void deleteFile(const string& name) {
    vector<DirEntry> d = loadDir();
    int idx = findInDir(d, name);
    if (idx < 0) throw runtime_error("no such file: " + name);

    int inum = d[idx].inum;
    Inode ino;
    readInode(inum, ino);
    int blocks = (ino.size + BLOCK_SIZE - 1) / BLOCK_SIZE;
    for (int i = 0; i < blocks; i++) freeBlock(ino.direct[i]);

    memset(&ino, 0, sizeof(ino));        // type becomes T_FREE
    writeInode(inum, ino);
    setBit(inodeMap, inum, 0);

    d.erase(d.begin() + idx);
    saveDir(d);                          // also saves the bitmaps
    saveBitmaps();
}

int lookup(const string& name) {
    vector<DirEntry> d = loadDir();
    int idx = findInDir(d, name);
    if (idx < 0) throw runtime_error("no such file: " + name);
    return d[idx].inum;
}

// ---------------------------------------------------------------- shell

const char* HELP =
    "Commands:\n"
    "  ls                      list files (with inode numbers)\n"
    "  create <name>           make an empty file\n"
    "  write <name> <text>     replace the content of a file (creates it if needed)\n"
    "  append <name> <text>    add text at the end of a file\n"
    "  read <name>             show the content of a file     (also: cat)\n"
    "  delete <name>           delete a file                  (also: rm)\n"
    "  rename <old> <new>      rename a file\n"
    "  format                  erase the whole disk\n"
    "  exit                    quit\n"
    "In <text>, write \\n for a new line.\n";

string unescape(const string& s) {
    string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == 'n') { out += '\n'; i++; }
        else out += s[i];
    }
    return out;
}

void cmdLs() {
    vector<DirEntry> d = loadDir();
    if (d.empty()) { cout << "(no files)\n"; return; }
    cout << left << setw(8) << "inode" << setw(30) << "name" << "size\n";
    for (auto& e : d) {
        Inode ino;
        readInode(e.inum, ino);
        cout << left << setw(8) << e.inum << setw(30) << e.name << ino.size << "\n";
    }
    cout << d.size() << " file(s)\n";
}


// returns false when the user wants to quit
bool runCommand(const string& line) {
    istringstream ss(line);
    string cmd, name, rest;
    ss >> cmd >> name;
    getline(ss, rest);
    if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
    while (!rest.empty() && (rest.back() == '\r' || rest.back() == '\n')) rest.pop_back();

    if (cmd.empty()) return true;
    if (cmd == "exit" || cmd == "quit") return false;

    if (cmd == "help") {
        cout << HELP;
    } 
    else if (cmd == "ls") {
        cmdLs();
    }
    else if (cmd == "create") {
        createFile(name);
        cout << "created " << name << "\n";
    } 
    else if (cmd == "write") {
        checkName(name);
        vector<DirEntry> d = loadDir();
        bool isNew = (findInDir(d, name) < 0);
        if (isNew) createFile(name);
        string text = unescape(rest);
        try {
            writeData(lookup(name), text);
        } catch (exception&) {
            if (isNew) deleteFile(name);     // don't leave an empty file behind
            throw;
        }
        cout << "wrote " << text.size() << " bytes to " << name << "\n";
    } 
    else if (cmd == "append") {
        int inum = lookup(name);
        string text = unescape(rest);
        writeData(inum, readData(inum) + text);
        cout << "appended " << text.size() << " bytes to " << name << "\n";
    } 
    else if (cmd == "read" || cmd == "cat") {
        string data = readData(lookup(name));
        cout << data;
        if (data.empty() || data.back() != '\n') cout << "\n";
    } 
    else if (cmd == "delete" || cmd == "rm") {
        deleteFile(name);
        cout << "deleted " << name << "\n";
    } 
    else if (cmd == "rename") {
        string newName = rest;
        checkName(newName);
        vector<DirEntry> d = loadDir();
        int idx = findInDir(d, name);
        if (idx < 0) throw runtime_error("no such file: " + name);
        if (findInDir(d, newName) >= 0) throw runtime_error(newName + " already exists");
        memset(d[idx].name, 0, NAME_LEN);
        strncpy(d[idx].name, newName.c_str(), NAME_LEN - 1);
        saveDir(d);
        cout << name << " -> " << newName << "\n";
    } 
    else if (cmd == "format") {
        cout << "This erases everything on " << diskName << ". Continue? (y/n) " << flush;
        string ans;
        getline(cin, ans);
        if (ans == "y" || ans == "Y") { formatDisk(); cout << "disk formatted\n"; }
        else cout << "cancelled\n";
    } 
    else {
        throw runtime_error("unknown command '" + cmd + "' (type help)");
    }
    return true;
}


int main(int argc, char** argv) {
    if (argc > 1) diskName = argv[1];

    try {
        // open the disk, or set up a brand new one on the first run
        disk.open(diskName, ios::in | ios::out | ios::binary);
        if (!disk.is_open()) {
            formatDisk();
            cout << "No disk found, created a new one: " << diskName << "\n";
        } else if (!loadDisk()) {
            cout << diskName << " is not a MyFS disk. Delete it or pass another file name.\n";
            return 1;
        } else {
            cout << "Loaded existing disk: " << diskName << "\n";
        }
    } catch (exception& e) {
        cout << "error: " << e.what() << "\n";
        return 1;
    }

    cout << "MyFS shell - type 'help' for commands, 'exit' to quit\n\n";
    string line;
    while (true) {
        cout << "myfs> " << flush;
        if (!getline(cin, line)) { cout << "\n"; break; }
        try {
            if (!runCommand(line)) break;
        } catch (exception& e) {
            cout << "error: " << e.what() << "\n";
        }
        cout<<endl;
    }
    return 0;
}
