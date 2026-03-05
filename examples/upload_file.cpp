#include <ftp_client/ftp_client.hpp>

#include <iostream>
#include <vector>

static void run_example()
{
  ftp_client::Options opt;
  opt.host = "ftp.example.com";
  opt.username = "user";
  opt.password = "password";

  ftp_client::Client client;

  auto r = client.connect_and_login(opt);
  if (!r.ok)
  {
    std::cerr << "Connect failed: " << r.error << "\n";
    return;
  }

  std::string text = "Hello from ftp_client library\n";
  std::vector<std::uint8_t> data(text.begin(), text.end());

  r = client.upload_file("upload.txt", data);
  if (!r.ok)
  {
    std::cerr << "Upload failed: " << r.error << "\n";
    return;
  }

  std::cout << "Upload successful\n";

  client.quit();
}

int main()
{
  run_example();
}
