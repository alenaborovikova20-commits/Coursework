#pragma once
#include "array.h"

enum class Probe { Linear, Double };
enum CellState { EMPTY, USED, DELETED };
struct HashCell {
	CellState state = EMPTY;
	long long value = 0;
	void* link = nullptr;};

class HashTable {
	private:
	Array keys;
	HashCell* cells = nullptr;
	int size = 0;
	int deleted = 0;
	Probe method;
	bool grow;
	int FindCell(const string& key, bool insert, size_t* probes) const;
	void Rebuild(int capacity);

	HashTable(const HashTable&);
	HashTable& operator=(const HashTable&);

	public:
	HashTable(int capacity = 17, Probe method = Probe::Linear, bool grow = true);
	int HGET(const string& key, size_t* probes = nullptr) const;
	void HPUSH(const string& key, long long value = 0, void* link = nullptr, size_t* probes = nullptr);
	bool HDEL(const string& key);
	long long Get(const string& key) const;
	void* GetLink(const string& key) const;
	~HashTable();
};
