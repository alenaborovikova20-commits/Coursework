#include "auth/Auth.h"
#include "common/Exceptions.h"
#include "record/RecordUtils.h"
#include <QByteArray>
#include <openssl/crypto.h>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

const int iterations = 600000;

bool HasUser(const Database& db){
	PGresult* result = db.Execute("auth/has_user.sql");
	bool exists = PQntuples(result) != 0;
	PQclear(result);
	return exists;
}

void HashPassword(const string& password, const unsigned char* salt, unsigned char* hash){
	if (PKCS5_PBKDF2_HMAC(password.data(), int(password.size()), salt, 16,
		iterations, EVP_sha256(), 32, hash) != 1){
		throw AppError("Не удалось вычислить хеш пароля.");
	}
}

string Hex(const unsigned char* bytes, int size){
	return "\\x" + QByteArray::fromRawData((const char*)bytes, size).toHex().toStdString();
}

void RegisterUser(const Database& db, const string& login, const string& password, int role){
	if (login.size() < 3 || !IsCode(login, 23)){
		throw InvalidInput("Логин", "От 3 до 23 латинских букв, цифр, дефисов или подчёркиваний.");
	}
	if (password.size() < 12 || password.size() > 128){
		throw InvalidInput("Пароль", "Допустимая длина от 12 до 128 байт.");
	}
	unsigned char salt[16]{};
	unsigned char hash[32]{};
	if (RAND_bytes(salt, sizeof(salt)) != 1){
		throw AppError("Не удалось получить случайную соль.");
	}
	HashPassword(password, salt, hash);

	string salt_text = Hex(salt, 16);
	string hash_text = Hex(hash, 32);
	OPENSSL_cleanse(hash, sizeof(hash));
	string role_text = to_string(role);
	const char* values[] = {login.c_str(), salt_text.c_str(), hash_text.c_str(), role_text.c_str()};
	PQclear(db.Execute("auth/create.sql", 4, values));
	OPENSSL_cleanse(hash_text.data(), hash_text.size());
}

int Login(const Database& db, const string& login, const string& password){
	if (!IsCode(login, 23) || login.size() < 3 || password.size() > 128){
		throw AuthError();
	}
	const char* name[] = {login.c_str()};
	PGresult* result = db.Execute("auth/login.sql", 1, name);
	QByteArray challenge = QByteArray::fromHex(PQgetvalue(result, 0, 0));
	PQclear(result);
	if (challenge.size() != 48){
		throw AuthError();
	}

	const unsigned char* salt = (const unsigned char*)challenge.constData();
	const unsigned char* nonce = salt + 16;
	unsigned char hash[32], answer[32];
	HashPassword(password, salt, hash);

	bool ok = HMAC(EVP_sha256(), hash, 32, nonce, 32, answer, nullptr) != nullptr;
	OPENSSL_cleanse(hash, 32);

	if (!ok){
		throw AuthError();
	}
	string proof = Hex(answer, 32);
	OPENSSL_cleanse(answer, 32);
	const char* values[] = {login.c_str(), proof.c_str()};
	result = db.Execute("auth/verify.sql", 2, values);

	OPENSSL_cleanse(proof.data(), proof.size());
	int role = PQgetisnull(result, 0, 0) ? -1 : atoi(PQgetvalue(result, 0, 0));
	PQclear(result);
	if (role < 0 || role > 2){
		throw AuthError();
	}
	return role;
}
