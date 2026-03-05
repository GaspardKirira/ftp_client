#include <ftp_client/ftp_client.hpp>

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

static void test_default_options()
{
  ftp_client::Options opt;
  assert(opt.port == 21);
  assert(opt.passive == true);
  assert(opt.username == "anonymous");
  assert(opt.password == "anonymous@");
  assert(opt.type == ftp_client::TransferType::binary);
}

static void test_result_shape()
{
  ftp_client::Result r;
  assert(r.ok == false);
  assert(r.last_code == 0);
  assert(r.error.empty());
}

static void test_list_entry_shape()
{
  ftp_client::ListEntry e;
  e.raw = "drwxr-xr-x  2 user group 4096 Jan 01 00:00 pub";
  e.name = "pub";
  assert(!e.raw.empty());
  assert(!e.name.empty());
}

static void test_client_smoke_no_connect()
{
  ftp_client::Client c;

  // not connected -> should fail deterministically
  auto r = c.command("NOOP");
  assert(!r.ok);
  assert(!r.error.empty());
}

static void test_public_api_compiles()
{
  ftp_client::Client c;

  // These calls should compile; we don't execute network actions here.
  // (Connect/login require a real FTP server.)
  (void)c.connected();
  (void)c.last_code();
  (void)c.last_message();
}

int main()
{
  test_default_options();
  test_result_shape();
  test_list_entry_shape();
  test_client_smoke_no_connect();
  test_public_api_compiles();

  std::cout << "[ftp_client] test_basic.cpp OK\n";
  return 0;
}
