#include "family_shell/auth_service.h"

#include "family_shell/json_util.h"

#include <windows.h>

#include <bcrypt.h>

#include <iomanip>
#include <sstream>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

namespace family_shell {
namespace {

constexpr ULONG kSaltBytes = 16;
constexpr ULONG kHashBytes = 32;
constexpr ULONGLONG kIterations = 100000;

std::string ToHex(const BYTE* data, size_t len) {
  std::ostringstream o;
  o << std::hex << std::setfill('0');
  for (size_t i = 0; i < len; ++i) {
    o << std::setw(2) << static_cast<int>(data[i]);
  }
  return o.str();
}

bool FromHex(const std::string& hex, std::vector<BYTE>* out) {
  if (hex.size() % 2 != 0) {
    return false;
  }
  out->clear();
  out->reserve(hex.size() / 2);
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') {
      return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
      return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
      return c - 'A' + 10;
    }
    return -1;
  };
  for (size_t i = 0; i < hex.size(); i += 2) {
    int hi = nibble(hex[i]);
    int lo = nibble(hex[i + 1]);
    if (hi < 0 || lo < 0) {
      return false;
    }
    out->push_back(static_cast<BYTE>((hi << 4) | lo));
  }
  return true;
}

bool ConstantTimeEqual(const std::vector<BYTE>& a, const std::vector<BYTE>& b) {
  if (a.size() != b.size()) {
    return false;
  }
  BYTE diff = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    diff |= static_cast<BYTE>(a[i] ^ b[i]);
  }
  return diff == 0;
}

bool Derive(const std::wstring& password,
            const std::vector<BYTE>& salt,
            std::vector<BYTE>* hash,
            std::wstring* error) {
  std::string passUtf8 = json_util::Narrow(password);
  hash->assign(kHashBytes, 0);

  BCRYPT_ALG_HANDLE alg = nullptr;
  NTSTATUS st =
      BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG);
  if (!BCRYPT_SUCCESS(st) || !alg) {
    if (error) {
      *error = L"BCryptOpenAlgorithmProvider failed";
    }
    return false;
  }

  st = BCryptDeriveKeyPBKDF2(alg, reinterpret_cast<PUCHAR>(const_cast<char*>(passUtf8.data())),
                             static_cast<ULONG>(passUtf8.size()), const_cast<PUCHAR>(salt.data()),
                             static_cast<ULONG>(salt.size()), kIterations, hash->data(), kHashBytes, 0);
  BCryptCloseAlgorithmProvider(alg, 0);
  if (!BCRYPT_SUCCESS(st)) {
    if (error) {
      *error = L"BCryptDeriveKeyPBKDF2 failed";
    }
    return false;
  }
  return true;
}

bool IsProcessElevated() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    return false;
  }
  TOKEN_ELEVATION elevation = {};
  DWORD size = 0;
  BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
  CloseHandle(token);
  return ok && elevation.TokenIsElevated;
}

}  // namespace

bool AuthService::hasPassword(const AppConfig& config) const {
  return !config.passwordHash.empty() && !config.passwordSalt.empty();
}

bool AuthService::setPassword(AppConfig* config, const std::wstring& password, std::wstring* error) {
  if (!config) {
    return false;
  }
  if (password.empty()) {
    if (error) {
      *error = L"Password must not be empty";
    }
    return false;
  }
  std::vector<BYTE> salt(kSaltBytes);
  NTSTATUS st = BCryptGenRandom(nullptr, salt.data(), kSaltBytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
  if (!BCRYPT_SUCCESS(st)) {
    if (error) {
      *error = L"BCryptGenRandom failed";
    }
    return false;
  }
  std::vector<BYTE> hash;
  if (!Derive(password, salt, &hash, error)) {
    return false;
  }
  config->passwordSalt = ToHex(salt.data(), salt.size());
  config->passwordHash = ToHex(hash.data(), hash.size());
  return true;
}

bool AuthService::verify(const AppConfig& config, const std::wstring& password) const {
  if (!hasPassword(config)) {
    return false;
  }
  std::vector<BYTE> salt;
  std::vector<BYTE> expected;
  if (!FromHex(config.passwordSalt, &salt) || !FromHex(config.passwordHash, &expected)) {
    return false;
  }
  std::vector<BYTE> actual;
  std::wstring err;
  if (!Derive(password, salt, &actual, &err)) {
    return false;
  }
  return ConstantTimeEqual(expected, actual);
}

bool AuthService::changePassword(AppConfig* config,
                                 const std::wstring& oldPassword,
                                 const std::wstring& newPassword,
                                 std::wstring* error) {
  if (!config) {
    return false;
  }
  if (!verify(*config, oldPassword)) {
    if (error) {
      *error = L"Old password incorrect";
    }
    return false;
  }
  return setPassword(config, newPassword, error);
}

bool AuthService::resetPasswordAsAdmin(AppConfig* config,
                                       const std::wstring& newPassword,
                                       std::wstring* error) {
  if (!IsProcessElevated()) {
    if (error) {
      *error = L"Administrator elevation required to reset password";
    }
    return false;
  }
  return setPassword(config, newPassword, error);
}

}  // namespace family_shell
