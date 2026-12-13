#pragma once
#include "record/Transaction.h"
#include "storage/Database.h"

class TransactionStore{
	public:
		const Database& db;
		TransactionStore(const Database& db);
		PGresult* read_query = nullptr;
		int row = 0;
		~TransactionStore();
		TransactionStore(const TransactionStore&) = delete;
		TransactionStore& operator=(const TransactionStore&) = delete;
		Transaction Find(uint64_t id);
		void Review(const Transaction& txn, const string& decision, const string& reason);
		void OpenRead();
		bool ReadNext(Transaction& txn);
		void CloseRead();
		void Add(const Transaction& txn);
		void Edit(const Transaction& txn, const string& reason);
		void Remove(const Transaction& txn);
		string Export();
};
