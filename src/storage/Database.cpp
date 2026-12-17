#include "storage/Database.h"
#include "common/Exceptions.h"
#include "Queries.h"

string ReadSql(const string& path){
	for (const SqlQuery& query : queries){
		if (path == query.path){
			return query.text;
		}
	}
	throw AppError("Не найден запрос: " + path);
}

Database::Database(){
	connection = PQconnectdb("connect_timeout=5");
	if (connection == nullptr || PQstatus(connection) != CONNECTION_OK){
		if (connection != nullptr){
			PQfinish(connection);
		}
		throw AppError("Не удалось подключиться к PostgreSQL. Проверьте настройки подключения.");
	}
}

PGresult* Database::Execute(const string& path, int count, const char* const* values) const{
	string query = ReadSql(path);
	PGresult* result = PQexecParams(connection, query.c_str(), count, nullptr, values, nullptr, nullptr, 0);
	if (result == nullptr){
		throw AppError("Не удалось выполнить запрос.");
	}
	ExecStatusType status = PQresultStatus(result);
	if (status != PGRES_COMMAND_OK && status != PGRES_TUPLES_OK){
		string state = PQresultErrorField(result, PG_DIAG_SQLSTATE) ? PQresultErrorField(result, PG_DIAG_SQLSTATE) : "";
		string message = "Ошибка запроса " + path;
		if (state == "P0001" || state == "42501"){
			message = PQresultErrorField(result, PG_DIAG_MESSAGE_PRIMARY);
		}
		if (state == "23505"){
			message = "Такая запись уже существует.";
		}
		PQclear(result);
		throw AppError(message);
	}
	return result;
}

Database::~Database(){
	PQfinish(connection);
}
