#pragma once
#include <string>
#include <libpq-fe.h>

using namespace std;

class Database{
	public:
		PGconn* connection = nullptr;
		Database();
		PGresult* Execute(const string& path, int count = 0, const char* const* values = nullptr) const;
		
		Database(const Database&) = delete;
		Database& operator=(const Database&) = delete;
		~Database();
};

string ReadSql(const string& path);
