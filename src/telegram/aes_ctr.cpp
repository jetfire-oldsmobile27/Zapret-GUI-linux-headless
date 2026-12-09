#include "telegram/aes_ctr.hpp"

#include <algorithm>

namespace zapret::telegram {

AesCtr::AesCtr(const QByteArray& key, const QByteArray& iv)
{
    if (key.size() != 32 || iv.size() != 16) {
        return;
    }
    context_ = EVP_CIPHER_CTX_new();
    if (context_ == nullptr) {
        return;
    }
    if (EVP_EncryptInit_ex(context_, EVP_aes_256_ctr(), nullptr,
                           reinterpret_cast<const unsigned char*>(key.constData()),
                           reinterpret_cast<const unsigned char*>(iv.constData()))
        != 1) {
        EVP_CIPHER_CTX_free(context_);
        context_ = nullptr;
    }
}

AesCtr::~AesCtr()
{
    if (context_ != nullptr) {
        EVP_CIPHER_CTX_free(context_);
    }
}

QByteArray AesCtr::update(const QByteArray& data)
{
    if (context_ == nullptr || data.isEmpty()) {
        return {};
    }
    QByteArray output(data.size() + EVP_MAX_BLOCK_LENGTH, Qt::Uninitialized);
    int written = 0;
    if (EVP_EncryptUpdate(context_,
                          reinterpret_cast<unsigned char*>(output.data()), &written,
                          reinterpret_cast<const unsigned char*>(data.constData()),
                          data.size())
        != 1) {
        return {};
    }
    output.resize(written);
    return output;
}

}  // namespace zapret::telegram
