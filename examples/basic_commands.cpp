#include <ftp_client/ftp_client.hpp>

#include <iostream>

static void run_example()
{
  ftp_client::Options opt;
  opt.host = "ftp.gnu.org";

  ftp_client::Client client;

  auto r = client.connect_and_login(opt);
  if (!r.ok)
  {
    std::cerr << "Connect failed: " << r.error << "\n";
    return;
  }

  std::string pwd;

  r = client.pwd(pwd);
  if (r.ok)
  {
    std::cout << "PWD: " << pwd << "\n";
  }

  client.noop();

  client.quit();
}

int main()
{
  run_example();
}
