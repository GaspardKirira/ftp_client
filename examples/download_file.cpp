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

  std::vector<std::uint8_t> data;

  r = client.download_file("/README", data);
  if (!r.ok)
  {
    std::cerr << "Download failed: " << r.error << "\n";
    return;
  }

  std::cout << "Downloaded bytes: " << data.size() << "\n";

  client.quit();
}

int main()
{
  run_example();
}
