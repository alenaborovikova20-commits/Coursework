#pragma once
#include <QByteArray>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include "common/Exceptions.h"

const int copy_limit = 100 * 1024 * 1024;

inline QByteArray BackupCrypto(const QByteArray& data, const QByteArray& password, bool encrypt){
	const int header = 48;
	if (password.size() < 12 || password.size() > 128){
		throw AppError("Пароль копии должен занимать от 12 до 128 байт.");
	}
	if (data.size() > copy_limit || (encrypt && data.size() > copy_limit - header)){
		throw AppError("Размер копии превышает 100 МБ.");}

	QByteArray salt(16, 0), nonce(12, 0), tag(16, 0);
	QByteArray input = data;
	if (encrypt){
		if (RAND_bytes((unsigned char*)salt.data(), 16) != 1 || RAND_bytes((unsigned char*)nonce.data(), 12) != 1){
			throw AppError("Ошибка генератора случайных чисел.");}}
		else{
		if (data.size() < header || !data.startsWith("AF02")){throw AppError("Неверный формат копии.");}
		salt = data.mid(4,16);
		nonce = data.mid(20,12);
		tag = data.mid(32,16);
		input = data.mid(header);}


	QByteArray output(input.size() + 16, 0);
	unsigned char key[32];
	if (PKCS5_PBKDF2_HMAC(password.data(), password.size(), (unsigned char*)salt.data(), 16, 600000, EVP_sha256(), 32, key) != 1){throw AppError("Ошибка получения ключа.");}

	EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
	bool ok = ctx && EVP_CipherInit_ex(ctx, EVP_aes_256_gcm(), nullptr, key, (unsigned char*)nonce.data(), encrypt) == 1;
	OPENSSL_cleanse(key, 32);

	int size = 0, tail = 0;
	unsigned char* out = (unsigned char*)output.data();

	if (ok && !encrypt){ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, tag.data()) == 1;}
	if (ok){ok = EVP_CipherUpdate(ctx, out, &size, (unsigned char*)input.data(), input.size()) == 1;}
	if (ok){ok = EVP_CipherFinal_ex(ctx, out + size, &tail) == 1;}
	if (ok && encrypt){ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag.data()) == 1;}
	EVP_CIPHER_CTX_free(ctx);

	if (!ok){throw AppError("Неверный пароль или нарушена целостность копии.");}
	output.resize(size + tail);
	if (encrypt){return QByteArray("AF02") + salt + nonce + tag + output;}
	return output;
}
