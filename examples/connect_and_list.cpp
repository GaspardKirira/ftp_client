#include <ftp_client/ftp_client.hpp>

#include <iostream>
#include <vector>

static void run_example()
{
  ftp_client::Options opt;
  opt.host = "ftp.gnu.org";
  opt.username = "anonymous";
  opt.password = "anonymous@example.com";

  ftp_client::Client client;

  auto r = client.connect_and_login(opt);
  if (!r.ok)
  {
    std::cerr << "Connect failed: " << r.error << "\n";
    return;
  }

  std::vector<ftp_client::ListEntry> entries;

  r = client.list("/", entries);
  if (!r.ok)
  {
    std::cerr << "LIST failed: " << r.error << "\n";
    return;
  }

  std::cout << "Directory entries:\n";

  for (const auto &e : entries)
  {
    std::cout << " - " << e.name << "\n";
  }

  client.quit();
}

int main()
{
  run_example();
}
