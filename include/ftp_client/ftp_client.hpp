/**
 * @file ftp_client.hpp
 * @brief Minimal FTP client for file transfer automation over TCP (control + data connections).
 *
 * This is a small, deterministic FTP client that implements the classic FTP workflow:
 * - Connect to control channel (TCP)
 * - USER/PASS login
 * - Configure transfer (TYPE, MODE, STRU)
 * - Passive mode (PASV) data channel
 * - LIST / NLST / RETR / STOR transfers
 *
 * Supported commands (core):
 * - USER, PASS, QUIT, NOOP, PWD, CWD, CDUP, MKD, RMD, DELE, RNFR, RNTO, SIZE, MDTM
 * - TYPE (A/I)
 * - PASV (recommended), optional PORT (active mode) is not implemented
 * - LIST, NLST, RETR, STOR
 *
 * Notes and non-goals (intentionally minimal):
 * - FTPS is NOT implemented (no AUTH TLS / PROT P). Use a dedicated FTPS library for TLS.
 * - IPv6 EPSV is not implemented (PASV only). You can extend to EPSV if needed.
 * - No automatic directory recursion, no resume (REST), no FXP, no MLSD.
 * - The parser is pragmatic: it reads server replies and supports multi-line replies.
 *
 * Header-only. C++17+.
 */

#ifndef FTP_CLIENT_FTP_CLIENT_HPP
#define FTP_CLIENT_FTP_CLIENT_HPP

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include <chrono>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace ftp_client
{
  /**
   * @brief FTP transfer type.
   *
   * ASCII is mostly for text. Binary is recommended for most files.
   */
  enum class TransferType
  {
    ascii,
    binary
  };

  /**
   * @brief Client options controlling connection behavior.
   */
  struct Options
  {
    std::string host;                         ///< FTP server host (e.g. "ftp.example.com")
    uint16_t port = 21;                       ///< FTP server port (default 21)
    int timeout_ms = 5000;                    ///< Best-effort socket timeout in milliseconds (platform dependent)
    bool passive = true;                      ///< Use PASV (recommended). Active mode not implemented.
    TransferType type = TransferType::binary; ///< Default transfer type (binary recommended)

    // Authentication
    std::string username = "anonymous";  ///< USER
    std::string password = "anonymous@"; ///< PASS

    // Optional behavior
    bool allow_non_2xx_on_quit = true; ///< tolerate QUIT failures on shutdown
  };

  /**
   * @brief Result of an FTP operation or session action.
   */
  struct Result
  {
    bool ok = false;          ///< True when operation succeeded
    int last_code = 0;        ///< Last parsed FTP reply code (e.g. 220, 230, 150, 226, 550)
    std::string last_message; ///< Last reply line(s), joined with '\n' for multi-line replies
    std::string error;        ///< Error string if ok == false
  };

  /**
   * @brief A directory entry returned by LIST parsing (best effort).
   *
   * LIST formats vary across servers. This is a minimal heuristic:
   * - raw: the original line
   * - name: best-effort extracted name
   */
  struct ListEntry
  {
    std::string raw;
    std::string name;
  };

  /**
   * @brief A minimal FTP session object (connect, login, commands, transfers).
   *
   * Usage:
   *   ftp_client::Client c;
   *   auto r = c.connect_and_login(opt);
   *   if (!r.ok) ...
   *   c.cwd("/pub");
   *   c.download_file("readme.txt", out_bytes);
   *   c.quit();
   */
  class Client
  {
  public:
    Client() = default;
    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;

    ~Client()
    {
      // best effort: don't throw from destructor
      try
      {
        if (is_connected_)
          (void)quit();
      }
      catch (...)
      {
      }
      close_control();
#if defined(_WIN32)
      if (wsa_ok_)
        WSACleanup();
#endif
    }

    /**
     * @brief Connect to the FTP server control channel and login (USER/PASS).
     */
    Result connect_and_login(const Options &opt)
    {
      opt_ = opt;

#if defined(_WIN32)
      if (!wsa_ok_)
      {
        WSADATA wsa{};
        wsa_ok_ = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
        if (!wsa_ok_)
          return fail("ftp_client: WSAStartup failed");
      }
#endif

      if (opt_.host.empty())
        return fail("ftp_client: missing host");

      close_control();

      control_fd_ = detail::connect_tcp(opt_.host, opt_.port);
      if (control_fd_ < 0)
        return fail("ftp_client: connect failed");

      is_connected_ = true;

      // Read greeting (220 expected)
      int code = 0;
      std::string msg;
      if (!detail::read_reply(control_fd_, code, msg))
        return fail("ftp_client: failed to read greeting");
      last_code_ = code;
      last_msg_ = msg;

      if (!detail::code_is_positive(code))
        return fail("ftp_client: server rejected greeting");

      // USER
      {
        auto r = command("USER " + opt_.username);
        if (!r.ok)
          return r;

        // 230 means logged in (no password required)
        if (r.last_code == 230)
        {
          (void)set_type(opt_.type);
          return ok(r.last_code, r.last_message);
        }

        // 331 means need password
        if (r.last_code != 331)
          return fail_with_last("ftp_client: USER rejected");
      }

      // PASS
      {
        auto r = command("PASS " + opt_.password);
        if (!r.ok)
          return r;

        if (r.last_code != 230)
          return fail_with_last("ftp_client: PASS rejected");
      }

      (void)set_type(opt_.type);
      return ok(last_code_, last_msg_);
    }

    /**
     * @brief Whether a control connection is currently open.
     */
    bool connected() const { return is_connected_; }

    /**
     * @brief Send a raw FTP command and parse the reply.
     *
     * @param cmd Command without CRLF (e.g. "PWD")
     */
    Result command(const std::string &cmd)
    {
      if (!is_connected_ || control_fd_ < 0)
        return fail("ftp_client: not connected");

      if (!detail::write_all(control_fd_, cmd))
        return fail("ftp_client: send failed");
      if (!detail::write_all(control_fd_, "\r\n"))
        return fail("ftp_client: send failed");

      int code = 0;
      std::string msg;
      if (!detail::read_reply(control_fd_, code, msg))
        return fail("ftp_client: failed to read reply");

      last_code_ = code;
      last_msg_ = msg;

      if (!detail::code_is_positive(code))
        return fail_with_last("ftp_client: command failed");

      return ok(code, msg);
    }

    /**
     * @brief Gracefully close the session (QUIT).
     */
    Result quit()
    {
      if (!is_connected_)
        return ok(last_code_, last_msg_);

      // QUIT might fail if server already closed, tolerate depending on option.
      auto r = command("QUIT");
      if (!r.ok && opt_.allow_non_2xx_on_quit)
      {
        is_connected_ = false;
        close_control();
        return ok(last_code_, last_msg_);
      }

      is_connected_ = false;
      close_control();
      return r;
    }

    /**
     * @brief NOOP keep-alive.
     */
    Result noop() { return command("NOOP"); }

    /**
     * @brief Print working directory (PWD).
     */
    Result pwd(std::string &out)
    {
      auto r = command("PWD");
      if (!r.ok)
        return r;
      out = r.last_message;
      return r;
    }

    /**
     * @brief Change working directory (CWD).
     */
    Result cwd(const std::string &path)
    {
      return command("CWD " + path);
    }

    /**
     * @brief Go to parent directory (CDUP).
     */
    Result cdup()
    {
      return command("CDUP");
    }

    /**
     * @brief Make directory (MKD).
     */
    Result mkd(const std::string &path)
    {
      return command("MKD " + path);
    }

    /**
     * @brief Remove directory (RMD).
     */
    Result rmd(const std::string &path)
    {
      return command("RMD " + path);
    }

    /**
     * @brief Delete file (DELE).
     */
    Result dele(const std::string &path)
    {
      return command("DELE " + path);
    }

    /**
     * @brief Rename a file or directory (RNFR/RNTO).
     */
    Result rename(const std::string &from, const std::string &to)
    {
      auto r1 = command("RNFR " + from);
      if (!r1.ok)
        return r1;
      if (r1.last_code != 350)
        return fail_with_last("ftp_client: RNFR rejected");

      auto r2 = command("RNTO " + to);
      return r2;
    }

    /**
     * @brief Set transfer type to ASCII or Binary (TYPE A / TYPE I).
     */
    Result set_type(TransferType t)
    {
      const char *cmd = (t == TransferType::binary) ? "TYPE I" : "TYPE A";
      return command(cmd);
    }

    /**
     * @brief Get file size using SIZE.
     *
     * Many servers require binary type for SIZE to behave consistently.
     */
    Result size(const std::string &path, std::uint64_t &out_bytes)
    {
      out_bytes = 0;
      auto r = command("SIZE " + path);
      if (!r.ok)
        return r;

      // typical reply: "213 12345"
      const auto pos = r.last_message.find(' ');
      if (pos == std::string::npos)
        return fail_with_last("ftp_client: SIZE parse failed");

      const std::string num = r.last_message.substr(pos + 1);
      out_bytes = (std::uint64_t)std::strtoull(num.c_str(), nullptr, 10);
      return r;
    }

    /**
     * @brief Get file modification time using MDTM.
     *
     * Reply usually: "213 YYYYMMDDHHMMSS"
     * This method returns the raw timestamp string in out_ts.
     */
    Result mdtm(const std::string &path, std::string &out_ts)
    {
      out_ts.clear();
      auto r = command("MDTM " + path);
      if (!r.ok)
        return r;

      const auto pos = r.last_message.find(' ');
      if (pos == std::string::npos)
        return fail_with_last("ftp_client: MDTM parse failed");

      out_ts = r.last_message.substr(pos + 1);
      return r;
    }

    /**
     * @brief List directory entries using LIST (human-readable format, server-specific).
     *
     * @param path Optional path. If empty, server lists current directory.
     * @param out_entries Best-effort parsed entries (raw lines preserved).
     */
    Result list(const std::string &path, std::vector<ListEntry> &out_entries)
    {
      out_entries.clear();

      std::string data;
      auto r = data_command_read_all("LIST" + (path.empty() ? "" : " " + path), data);
      if (!r.ok)
        return r;

      out_entries = detail::parse_list_lines(data);
      return r;
    }

    /**
     * @brief List names using NLST (names only, still server-dependent).
     */
    Result nlst(const std::string &path, std::vector<std::string> &out_names)
    {
      out_names.clear();

      std::string data;
      auto r = data_command_read_all("NLST" + (path.empty() ? "" : " " + path), data);
      if (!r.ok)
        return r;

      out_names = detail::split_lines(data);
      // trim empty trailing lines
      while (!out_names.empty() && out_names.back().empty())
        out_names.pop_back();
      return r;
    }

    /**
     * @brief Download a remote file into a byte buffer (RETR).
     *
     * @param remote_path Remote path or filename.
     * @param out_data Output bytes.
     */
    Result download_file(const std::string &remote_path, std::vector<std::uint8_t> &out_data)
    {
      out_data.clear();

      std::string data;
      auto r = data_command_read_all("RETR " + remote_path, data);
      if (!r.ok)
        return r;

      out_data.assign(data.begin(), data.end());
      return r;
    }

    /**
     * @brief Download a remote file into a std::string (useful for text).
     */
    Result download_file_text(const std::string &remote_path, std::string &out_text)
    {
      out_text.clear();
      return data_command_read_all("RETR " + remote_path, out_text);
    }

    /**
     * @brief Upload a local buffer to the remote path (STOR).
     *
     * @param remote_path Remote path or filename.
     * @param data Data to upload.
     */
    Result upload_file(const std::string &remote_path, const std::vector<std::uint8_t> &data)
    {
      std::string s;
      s.assign((const char *)data.data(), (const char *)data.data() + data.size());
      return data_command_write_all("STOR " + remote_path, s);
    }

    /**
     * @brief Upload a text string to the remote path (STOR).
     */
    Result upload_file_text(const std::string &remote_path, const std::string &text)
    {
      return data_command_write_all("STOR " + remote_path, text);
    }

    /**
     * @brief Return last FTP reply code for debugging.
     */
    int last_code() const { return last_code_; }

    /**
     * @brief Return last FTP reply message for debugging.
     */
    const std::string &last_message() const { return last_msg_; }

  private:
    Options opt_{};

    int control_fd_ = -1;
    bool is_connected_ = false;

    int last_code_ = 0;
    std::string last_msg_;

#if defined(_WIN32)
    bool wsa_ok_ = false;
#endif

    void close_control()
    {
      if (control_fd_ >= 0)
      {
        detail::close_fd(control_fd_);
        control_fd_ = -1;
      }
    }

    Result ok(int code, const std::string &msg)
    {
      Result r{};
      r.ok = true;
      r.last_code = code;
      r.last_message = msg;
      return r;
    }

    Result fail(const std::string &err)
    {
      Result r{};
      r.ok = false;
      r.last_code = last_code_;
      r.last_message = last_msg_;
      r.error = err;
      return r;
    }

    Result fail_with_last(const std::string &err)
    {
      Result r{};
      r.ok = false;
      r.last_code = last_code_;
      r.last_message = last_msg_;
      r.error = err + (last_msg_.empty() ? "" : (": " + last_msg_));
      return r;
    }

    // ----------------------------
    // Data connection helpers (PASV only)
    // ----------------------------

    Result open_passive_data_socket(int &out_fd)
    {
      out_fd = -1;

      if (!opt_.passive)
        return fail("ftp_client: active mode not implemented (set passive=true)");

      // Enter passive mode, parse host/port from "227 Entering Passive Mode (h1,h2,h3,h4,p1,p2)"
      auto r = command("PASV");
      if (!r.ok)
        return r;

      int h1 = 0, h2 = 0, h3 = 0, h4 = 0, p1 = 0, p2 = 0;
      if (!detail::parse_pasv_reply(r.last_message, h1, h2, h3, h4, p1, p2))
        return fail_with_last("ftp_client: PASV parse failed");

      const std::string ip = std::to_string(h1) + "." + std::to_string(h2) + "." + std::to_string(h3) + "." + std::to_string(h4);
      const uint16_t port = (uint16_t)((p1 << 8) | p2);

      int fd = detail::connect_tcp(ip, port);
      if (fd < 0)
        return fail("ftp_client: data connect failed");

      out_fd = fd;
      return ok(last_code_, last_msg_);
    }

    Result data_command_read_all(const std::string &cmd, std::string &out)
    {
      out.clear();

      int data_fd = -1;
      auto pr = open_passive_data_socket(data_fd);
      if (!pr.ok)
        return pr;

      // Send command that triggers transfer (LIST/RETR/NLST). Expect 150/125, then final 226/250.
      auto r1 = command(cmd);
      if (!r1.ok)
      {
        detail::close_fd(data_fd);
        return r1;
      }

      // Many servers return 150 (File status okay; about to open data connection)
      // or 125 (Data connection already open; transfer starting)
      if (!(r1.last_code == 150 || r1.last_code == 125))
      {
        detail::close_fd(data_fd);
        return fail_with_last("ftp_client: transfer not accepted");
      }

      // Read all data
      if (!detail::read_all(data_fd, out))
      {
        detail::close_fd(data_fd);
        return fail("ftp_client: data read failed");
      }

      detail::close_fd(data_fd);

      // Read final reply (usually 226 Transfer complete)
      int code2 = 0;
      std::string msg2;
      if (!detail::read_reply(control_fd_, code2, msg2))
        return fail("ftp_client: failed to read final reply");
      last_code_ = code2;
      last_msg_ = msg2;

      if (!detail::code_is_positive(code2))
        return fail_with_last("ftp_client: transfer failed");

      return ok(code2, msg2);
    }

    Result data_command_write_all(const std::string &cmd, const std::string &payload)
    {
      int data_fd = -1;
      auto pr = open_passive_data_socket(data_fd);
      if (!pr.ok)
        return pr;

      auto r1 = command(cmd);
      if (!r1.ok)
      {
        detail::close_fd(data_fd);
        return r1;
      }

      if (!(r1.last_code == 150 || r1.last_code == 125))
      {
        detail::close_fd(data_fd);
        return fail_with_last("ftp_client: upload not accepted");
      }

      if (!detail::write_all(data_fd, payload))
      {
        detail::close_fd(data_fd);
        return fail("ftp_client: data write failed");
      }

      detail::close_fd(data_fd);

      int code2 = 0;
      std::string msg2;
      if (!detail::read_reply(control_fd_, code2, msg2))
        return fail("ftp_client: failed to read final reply");
      last_code_ = code2;
      last_msg_ = msg2;

      if (!detail::code_is_positive(code2))
        return fail_with_last("ftp_client: upload failed");

      return ok(code2, msg2);
    }

    // ----------------------------
    // Implementation details
    // ----------------------------

    struct detail
    {
#if defined(_WIN32)
      static void close_fd(int fd)
      {
        if (fd != (int)INVALID_SOCKET)
          ::closesocket((SOCKET)fd);
      }
#else
      static void close_fd(int fd)
      {
        if (fd >= 0)
          ::close(fd);
      }
#endif

      static std::string trim_crlf(std::string s)
      {
        while (!s.empty() && (s.back() == '\r' || s.back() == '\n'))
          s.pop_back();
        return s;
      }

      static std::string to_lower(std::string s)
      {
        for (auto &c : s)
          c = (char)std::tolower((unsigned char)c);
        return s;
      }

      static bool write_all(int fd, const std::string &s)
      {
        const char *p = s.data();
        size_t left = s.size();

        while (left > 0)
        {
          int n = 0;
#if defined(_WIN32)
          n = ::send((SOCKET)fd, p, (int)left, 0);
#else
          n = (int)::send(fd, p, left, 0);
#endif
          if (n <= 0)
            return false;

          p += n;
          left -= (size_t)n;
        }
        return true;
      }

      static bool read_line(int fd, std::string &line)
      {
        line.clear();
        char c = 0;

        while (true)
        {
          int n = 0;
#if defined(_WIN32)
          n = ::recv((SOCKET)fd, &c, 1, 0);
#else
          n = (int)::recv(fd, &c, 1, 0);
#endif
          if (n <= 0)
            return false;

          line.push_back(c);

          if (line.size() >= 2 &&
              line[line.size() - 2] == '\r' &&
              line[line.size() - 1] == '\n')
            return true;

          if (line.size() > 8192)
            return false;
        }
      }

      static bool read_reply(int fd, int &code, std::string &msg)
      {
        // FTP reply: single or multi-line
        // 220-Welcome
        // 220-Feature
        // 220 End
        msg.clear();
        code = 0;

        std::string line;
        if (!read_line(fd, line))
          return false;

        line = trim_crlf(line);
        if (line.size() < 3)
          return false;

        code = std::atoi(line.substr(0, 3).c_str());
        msg += line;

        if (line.size() >= 4 && line[3] == '-')
        {
          while (true)
          {
            if (!read_line(fd, line))
              return false;
            line = trim_crlf(line);
            msg += "\n";
            msg += line;

            if (line.size() >= 4 &&
                std::atoi(line.substr(0, 3).c_str()) == code &&
                line[3] == ' ')
              break;
          }
        }

        return true;
      }

      static bool code_is_positive(int code)
      {
        // accept 1xx, 2xx, 3xx as "not a hard error" for flow control
        // but higher layers can enforce exact expected codes.
        return (code >= 100 && code < 400);
      }

      static int connect_tcp(const std::string &host, uint16_t port)
      {
        if (host.empty())
          return -1;

        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;

        addrinfo *res = nullptr;
        const std::string port_s = std::to_string(port);

        if (::getaddrinfo(host.c_str(), port_s.c_str(), &hints, &res) != 0)
          return -1;

        int sock = -1;

        for (addrinfo *p = res; p; p = p->ai_next)
        {
#if defined(_WIN32)
          SOCKET s = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
          if (s == INVALID_SOCKET)
            continue;
          if (::connect(s, p->ai_addr, (int)p->ai_addrlen) == 0)
          {
            sock = (int)s;
            break;
          }
          ::closesocket(s);
#else
          int s = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
          if (s < 0)
            continue;
          if (::connect(s, p->ai_addr, p->ai_addrlen) == 0)
          {
            sock = s;
            break;
          }
          ::close(s);
#endif
        }

        ::freeaddrinfo(res);
        return sock;
      }

      static bool read_all(int fd, std::string &out)
      {
        out.clear();
        char buf[16 * 1024];

        while (true)
        {
          int n = 0;
#if defined(_WIN32)
          n = ::recv((SOCKET)fd, buf, (int)sizeof(buf), 0);
#else
          n = (int)::recv(fd, buf, sizeof(buf), 0);
#endif
          if (n < 0)
            return false;
          if (n == 0)
            break;

          out.append(buf, buf + n);
        }

        return true;
      }

      static std::vector<std::string> split_lines(const std::string &s)
      {
        std::vector<std::string> out;
        std::string cur;
        cur.reserve(128);

        for (size_t i = 0; i < s.size(); ++i)
        {
          const char c = s[i];
          if (c == '\r')
            continue;
          if (c == '\n')
          {
            out.push_back(cur);
            cur.clear();
          }
          else
          {
            cur.push_back(c);
          }
        }
        if (!cur.empty())
          out.push_back(cur);

        // trim whitespace
        for (auto &x : out)
        {
          while (!x.empty() && (x.back() == ' ' || x.back() == '\t'))
            x.pop_back();
        }
        return out;
      }

      static std::vector<ListEntry> parse_list_lines(const std::string &data)
      {
        std::vector<ListEntry> entries;
        auto lines = split_lines(data);

        for (auto &ln : lines)
        {
          if (ln.empty())
            continue;

          ListEntry e{};
          e.raw = ln;

          // Heuristic: for UNIX-like LIST, name is usually after the 8th+ field.
          // We'll just take substring after the last space group as a fallback.
          // If there is " -> " (symlink), take left side.
          std::string name = ln;

          // trim trailing
          while (!name.empty() && (name.back() == ' ' || name.back() == '\t'))
            name.pop_back();

          // take after last space
          auto pos = name.find_last_of(" \t");
          if (pos != std::string::npos && pos + 1 < name.size())
            name = name.substr(pos + 1);

          // handle symlink "name -> target"
          auto arrow = name.find("->");
          if (arrow != std::string::npos)
          {
            // name might be "link" already, but if our heuristic failed, keep raw fallback
            name = name.substr(0, arrow);
            while (!name.empty() && (name.back() == ' ' || name.back() == '\t'))
              name.pop_back();
          }

          e.name = name;
          entries.push_back(std::move(e));
        }

        return entries;
      }

      static bool parse_pasv_reply(const std::string &reply, int &h1, int &h2, int &h3, int &h4, int &p1, int &p2)
      {
        // Look for "(h1,h2,h3,h4,p1,p2)"
        const auto l = reply.find('(');
        const auto r = reply.find(')');
        if (l == std::string::npos || r == std::string::npos || r <= l + 1)
          return false;

        const std::string inside = reply.substr(l + 1, r - l - 1);

        // parse 6 integers separated by commas (spaces tolerated)
        int vals[6] = {0, 0, 0, 0, 0, 0};
        int idx = 0;

        std::string cur;
        for (char c : inside)
        {
          if (c == ',' || c == ' ' || c == '\t')
          {
            if (!cur.empty())
            {
              if (idx >= 6)
                return false;
              vals[idx++] = std::atoi(cur.c_str());
              cur.clear();
            }
            continue;
          }
          if ((c >= '0' && c <= '9') || c == '-')
          {
            cur.push_back(c);
          }
          else
          {
            // ignore other chars
          }
        }

        if (!cur.empty())
        {
          if (idx >= 6)
            return false;
          vals[idx++] = std::atoi(cur.c_str());
        }

        if (idx != 6)
          return false;

        h1 = vals[0];
        h2 = vals[1];
        h3 = vals[2];
        h4 = vals[3];
        p1 = vals[4];
        p2 = vals[5];

        // basic sanity
        if (p1 < 0 || p1 > 255 || p2 < 0 || p2 > 255)
          return false;

        return true;
      }
    };
  };

} // namespace ftp_client

#endif // FTP_CLIENT_FTP_CLIENT_HPP
