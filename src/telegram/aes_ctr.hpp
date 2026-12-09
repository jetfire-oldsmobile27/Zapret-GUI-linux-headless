#pragma once

#include <QByteArray>

#include <openssl/evp.h>

namespace zapret::telegram {

class AesCtr final {
public:
    AesCtr(const QByteArray& key, const QByteArray& iv);
    ~AesCtr();

    AesCtr(const AesCtr&) = delete;
    AesCtr& operator=(const AesCtr&) = delete;
    AesCtr(AesCtr&&) = delete;
    AesCtr& operator=(AesCtr&&) = delete;

    [[nodiscard]] bool valid() const { return context_ != nullptr; }
    [[nodiscard]] QByteArray update(const QByteArray& data);

private:
    EVP_CIPHER_CTX* context_{nullptr};
};

}  // namespace zapret::telegram
