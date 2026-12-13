#pragma once
#include <iostream>
#include <string>
#include <stdexcept>
#include <cstdint>

using namespace std;

class Array {
	private:
	friend class HashTable;
	string* data = nullptr;
	int size = 0;

	Array(const Array&);
	Array& operator=(const Array&);

	public:
	Array() {}
	Array(int size);

	void Clear();
	void MSET(int index, const string& value);
	void Swap(Array& other);
	~Array();
};
