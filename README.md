# MyFS – A Simple File System

MyFS is a small file system simulator written in C++. It uses a normal binary file as a virtual disk and lets you perform basic file operations through a command-line shell.

The project demonstrates how a simple file system stores and manages files using blocks, inodes, and bitmaps.

## Features

- Create, delete, and rename files
- Read and write file contents
- Append text to existing files
- List files along with their inode numbers and sizes
- Keep file data between program runs using a virtual disk
- Manage free inodes and data blocks using bitmaps

## Disk Layout

The virtual disk contains **64 blocks**, with each block being **4 KB** in size (256 KB in total).

| Blocks | Purpose |
| ---    | --- |
| 0      | Superblock |
| 1      | Inode bitmap |
| 2      | Data bitmap |
| 3–7    | Inode table (80 inodes) |
| 8–63   | Data blocks (56 blocks) |

Each inode has 12 direct block pointers, so a file can hold up to **48 KB** of data. The root directory is stored using inode 0.

## Build and Run

Compile the project using:

    make


Run it with the default disk file:

    ./myfs


You can also provide a different disk file name:

    ./myfs mydisk.img


A new disk is created automatically when the selected disk file does not exist. Existing MyFS disks are loaded when you run the program again.

## Available Commands

| Command | Description |
| --- | --- |
| `help`                         | Show the available commands |
| `ls`                           | List all files |
| `create <name>`                | Create an empty file |
| `write <name> <text>`          | Create a file if needed and replace its content | 
| `append <name> <text>`         | Add text to an existing file |
| `read <name>` or `cat <name>`  | Display file contents |
| `delete <name>` or `rm <name>` | Delete a file |
| `rename <old> <new>`           | Rename a file |
| `format`                       | Format the disk and erase its contents |
| `exit` or `quit`               | Exit the shell |

Use `\n` in the text of a `write` or `append` command to insert a new line.

