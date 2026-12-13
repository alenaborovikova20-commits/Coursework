#include "storage/TransactionStore.h"
#include "common/Exceptions.h"
#include "record/RecordUtils.h"
#include <limits>

TransactionStore::TransactionStore(const Database& db) : db(db){}
TransactionStore::~TransactionStore(){CloseRead();}

void TransactionStore::OpenRead(){
	CloseRead();
	read_query = db.Execute("transactions/select.sql");
}

bool TransactionStore::ReadNext(Transaction& txn){
	if (read_query == nullptr){throw AppError("Запрос чтения не открыт.");}
	if (row >= PQntuples(read_query)){return false;}
	txn = Transaction{};
	txn.txn_id = ParseId("ID операции", PQgetvalue(read_query, row, 0));
	txn.account_id = ParseId("ID счёта", PQgetvalue(read_query, row, 1));
	txn.amount = ParseUnsigned("Сумма", PQgetvalue(read_query, row, 2), numeric_limits<int64_t>::max());
	txn.timestamp = ParseUnsigned("Время", PQgetvalue(read_query, row, 3), 4102444799);
	txn.txn_type = ParseUnsigned("Тип", PQgetvalue(read_query, row, 4), 3);
	txn.revision = stoi(PQgetvalue(read_query, row, 5));
	txn.version = ParseId("Версия", PQgetvalue(read_query, row, 6));
	txn.points = stoi(PQgetvalue(read_query, row, 7));
	txn.state = PQgetvalue(read_query, row, 8);
	txn.legacy = PQgetisnull(read_query, row, 9);
	if (txn.legacy){
		txn.rules[0] = txn.amount >= 10000000 ? 60 : 0;
		txn.rules[1] = txn.points - txn.rules[0];
	}else{
		for (int i = 0; i < 5; ++i){
			txn.rules[i] = ParseUnsigned("Баллы", PQgetvalue(read_query, row, 9+i), 100);
		}
	}
	++row;
	return true;
}

void TransactionStore::CloseRead(){
	if (read_query != nullptr){PQclear(read_query); read_query = nullptr;}
	row = 0;
}

string TransactionStore::Export(){
	PGresult* result = db.Execute("transactions/export.sql");
	string text = PQgetvalue(result, 0, 0);
	PQclear(result);
	return text;
}

void TransactionStore::Add(const Transaction& txn){
	string account = to_string(txn.account_id), money = to_string(txn.amount), type = to_string(txn.txn_type);
	const char* values[] = {account.c_str(), money.c_str(), type.c_str()};
	PQclear(db.Execute("transactions/insert.sql", 3, values));
}

void TransactionStore::Edit(const Transaction& txn, const string& reason){
	string account = to_string(txn.account_id), money = to_string(txn.amount), type = to_string(txn.txn_type);
	string id = to_string(txn.txn_id), version = to_string(txn.version);
	const char* values[] = {account.c_str(), money.c_str(), type.c_str(), id.c_str(), version.c_str(), reason.c_str()};
	PQclear(db.Execute("transactions/update.sql", 6, values));
}

void TransactionStore::Remove(const Transaction& txn){
	string id = to_string(txn.txn_id), version = to_string(txn.version);
	const char* values[] = {id.c_str(), version.c_str()};
	PQclear(db.Execute("transactions/delete.sql", 2, values));
}

Transaction TransactionStore::Find(uint64_t id){
	CloseRead();
	string key = to_string(id);
	const char* values[] = {key.c_str()};
	read_query = db.Execute("transactions/find.sql", 1, values);
	Transaction txn{};
	bool found = ReadNext(txn);
	CloseRead();
	if (!found){throw AppError("Операция не найдена.");}
	return txn;
}

void TransactionStore::Review(const Transaction& txn, const string& decision, const string& reason){
	string id = to_string(txn.txn_id);
	string version = to_string(txn.version);
	const char* values[] = {id.c_str(), decision.c_str(), reason.c_str(), version.c_str()};
	PQclear(db.Execute("transactions/review_add.sql", 4, values));
}
