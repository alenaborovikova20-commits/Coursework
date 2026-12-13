#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>

using namespace std;

class AppError : public runtime_error{
	public:
		using runtime_error::runtime_error;
};


class InvalidInput : public AppError{
	public:
		InvalidInput(const string& field, const string& reason) : AppError("Поле '" + field + "'. " + reason){}
};

class AuthError : public AppError{
	public:
		AuthError() : AppError("Неверный логин или пароль."){}
};
