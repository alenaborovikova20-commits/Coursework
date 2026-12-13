#include "hash_table.h"
#include <climits>
#include <cstdint>
#include <stdexcept>
#include <utility>

bool IsPrime(int n) {
	for (int i = 2; i <= n / i; ++i) {
		if (n % i == 0) return false;
	}
	return n >= 2;
}

HashTable::HashTable(int capacity, Probe method, bool grow) {
	if (capacity < 5) capacity = 5;
	while (!IsPrime(capacity)) ++capacity;
	Array tmp(capacity);
	keys.Swap(tmp);
	cells = new HashCell[capacity];
	this->method = method;
	this->grow = grow;
}

HashTable::~HashTable() { delete[] cells; }

uint64_t Hash(const string& key, unsigned int base) {
	uint64_t hash = 0;
	for (unsigned char ch : key) {
		hash = hash * base + ch;
	}
	return hash;
}

int HashTable::FindCell(const string& key,
					bool insert, size_t* probes) const {
	int capacity = keys.size;
	if (capacity == 0) return -1;

	int index = Hash(key, 31) % capacity;
	int step = 1;
	if (method == Probe::Double) {
		step += Hash(key, 37) % (capacity - 1);
	}
	int first_deleted = -1;

	for (int i = 0; i < capacity; ++i) {
		if (probes) ++*probes;
		CellState state = cells[index].state;
		if (state == USED && keys.data[index] == key) return index;
		if (state == EMPTY) {
			if (!insert) return -1;
			return first_deleted == -1 ? index : first_deleted;
		}
		if (state == DELETED && first_deleted == -1) first_deleted = index;
		long long next = index;
		index = (next + step) % capacity;
	}
	return insert ? first_deleted : -1;
}

int HashTable::HGET(const string& key, size_t* probes) const {
	return FindCell(key, false, probes);
}

void HashTable::Rebuild(int capacity) {
	HashTable new_table(capacity, method, false);
	for (int i = 0; i < keys.size; ++i) {
		HashCell cell = cells[i];
		if (cell.state == USED) {
			new_table.HPUSH(keys.data[i], cell.value, cell.link);
		}
	}
	new_table.grow = grow;
	keys.Swap(new_table.keys);
	swap(cells, new_table.cells);
	swap(size, new_table.size);
	swap(deleted, new_table.deleted);
	swap(method, new_table.method);
	swap(grow, new_table.grow);
}

void HashTable::HPUSH(const string& key, long long value,
		   void* link, size_t* probes) {
	int index = FindCell(key, true, probes);
	if (index != -1 && cells[index].state == USED) {
		cells[index].value = value;
		cells[index].link = link;
		return;
	}

	int capacity = keys.size;
	// Перестраиваем таблицу при заполнении на 70%.
	long long limit = (7LL * capacity + 9) / 10;
	if (grow && size + deleted + 1LL >= limit){
		if (size + 1LL >= limit){
			if (capacity > INT_MAX / 2) throw length_error("Хеш-таблица слишком велика");
			capacity *= 2;
		}
		Rebuild(capacity);
		index = FindCell(key, true, probes);
	}
	if (index == -1) throw runtime_error("Хеш-таблица заполнена");

	keys.MSET(index, key);
	if (cells[index].state == DELETED) --deleted;
	cells[index] = {USED, value, link};
	++size;
}

bool HashTable::HDEL(const string& key) {
	int index = HGET(key);
	if (index == -1) return false;
	keys.data[index].clear();
	cells[index] = {DELETED, 0, nullptr};
	--size;
	++deleted;
	return true;
}

long long HashTable::Get(const string& key) const {
	int i = HGET(key);
	if (i == -1) throw runtime_error("key not found");
	return cells[i].value;
}

void* HashTable::GetLink(const string& key) const {
	int index = HGET(key);
	if (index == -1) return nullptr;
	return cells[index].link;
}
