#pragma once
#include <cstdint>
#include "hash_table.h"

struct HistoryNode{
	int64_t timestamp;
	HistoryNode* next = nullptr;
	HistoryNode* owned_next = nullptr;};

class History{
	private:
	HashTable table;
	HistoryNode* nodes = nullptr;
	History(const History&);
	History& operator=(const History&);

	public:
	History();
	int Count(uint64_t account, int64_t timestamp);
	void Put(uint64_t account, int64_t timestamp);
	~History();
};
