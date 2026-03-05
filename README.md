# ftp_client

Minimal FTP client for file transfer automation.

`ftp_client` provides a small deterministic FTP client for interacting with
FTP servers using standard FTP commands over TCP.

Header-only. No external dependencies.

## Download

https://vixcpp.com/registry/pkg/gaspardkirira/ftp_client

## Why ftp_client?

File transfer automation is a common requirement in many backend systems:

- data synchronization
- automated backups
- log collection
- software distribution
- CI/CD pipelines
- infrastructure tools

Many C++ FTP solutions rely on large networking frameworks or complex dependencies.

`ftp_client` provides a minimal alternative.

It implements the essential FTP commands needed to interact with
FTP servers using a small and predictable codebase.

No framework required.

Just simple FTP communication.

## Features

- Connect to FTP servers over TCP
- Anonymous or authenticated login
- Passive mode (PASV) transfers
- Directory listing (LIST)
- File name listing (NLST)
- Download files (RETR)
- Upload files (STOR)
- File management commands (CWD, PWD, MKD, RMD, DELE)
- File rename (RNFR / RNTO)
- File size retrieval (SIZE)
- Modification time retrieval (MDTM)
- Binary and ASCII transfer modes
- Deterministic FTP protocol handling
- Header-only simplicity

No external dependencies required.

## Installation

### Using Vix Registry

```bash
vix add gaspardkirira/ftp_client
vix deps
```

### Manual

```bash
git clone https://github.com/GaspardKirira/ftp_client.git
```

Add the `include/` directory to your project.

## Dependency

Requires C++17 or newer.

The library has no external dependencies.

It uses only standard TCP sockets available on:

- Linux
- macOS
- Windows (Winsock)

## Quick examples

### Connect and list a directory

```cpp
#include <ftp_client/ftp_client.hpp>

#include <iostream>
#include <vector>

int main()
{
    ftp_client::Options opt;
    opt.host = "ftp.gnu.org";

    ftp_client::Client client;

    auto r = client.connect_and_login(opt);

    if (!r.ok)
        return 1;

    std::vector<ftp_client::ListEntry> entries;

    r = client.list("/", entries);

    if (!r.ok)
        return 1;

    for (const auto& e : entries)
        std::cout << e.name << "\n";

    client.quit();
}
```

### Download a file

```cpp
#include <ftp_client/ftp_client.hpp>

#include <vector>

int main()
{
    ftp_client::Options opt;
    opt.host = "ftp.gnu.org";

    ftp_client::Client client;

    auto r = client.connect_and_login(opt);

    if (!r.ok)
        return 1;

    std::vector<std::uint8_t> data;

    r = client.download_file("/README", data);

    if (!r.ok)
        return 1;

    client.quit();
}
```

### Upload a file

```cpp
#include <ftp_client/ftp_client.hpp>

#include <vector>
#include <string>

int main()
{
    ftp_client::Options opt;
    opt.host = "ftp.example.com";
    opt.username = "user";
    opt.password = "password";

    ftp_client::Client client;

    auto r = client.connect_and_login(opt);

    if (!r.ok)
        return 1;

    std::string text = "Hello FTP\n";

    std::vector<std::uint8_t> data(text.begin(), text.end());

    r = client.upload_file("upload.txt", data);

    if (!r.ok)
        return 1;

    client.quit();
}
```

## API overview

Main structures:

- `ftp_client::Options`
- `ftp_client::Client`
- `ftp_client::Result`
- `ftp_client::ListEntry`

Main operations:

- `connect_and_login()`
- `command()`
- `list()`
- `nlst()`
- `download_file()`
- `upload_file()`
- `cwd()`
- `pwd()`
- `mkd()`
- `rmd()`
- `dele()`
- `rename()`
- `size()`
- `mdtm()`
- `quit()`

## FTP workflow

The client follows the classic FTP protocol workflow:

1. CONNECT
2. USER
3. PASS
4. TYPE (binary or ASCII)
5. PASV
6. DATA COMMAND (LIST / RETR / STOR)
7. TRANSFER
8. QUIT

Transfers use passive mode (PASV) by default.

## Limitations

This implementation focuses on simplicity.

Not implemented:

- FTPS / TLS encryption
- Active FTP mode (PORT)
- EPSV / IPv6 passive mode
- Resume transfers (REST)
- Recursive directory transfers
- MLSD structured listings
- FXP transfers between servers

These features can be implemented on top of this layer if needed.

## Complexity

| Operation         | Time complexity |
|------------------|-----------------|
| FTP connection    | O(1) |
| Directory listing | O(n) |
| File transfer     | O(n) |

Where `n` is the transferred data size.

## Design principles

- Deterministic behavior
- Minimal implementation
- No framework dependencies
- Header-only simplicity
- Predictable FTP protocol handling

This library focuses strictly on basic FTP automation.

If you need:

- distributed file transfers
- advanced FTP features
- encrypted transfers
- large scale synchronization

Build them on top of this layer.

## Tests

Run:

```bash
vix build
vix test
```

Tests verify:

- options defaults
- result structure
- API behavior
- client lifecycle

## License

MIT License
Copyright (c) Gaspard Kirira

