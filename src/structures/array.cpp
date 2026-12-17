#include "array.h"
#include <utility>

void Array::Clear() {
	delete[] data;
	data = nullptr;
	size = 0;
}

void Array::MSET(int index, const string& value) {
	if (index < 0 || index >= size) return;
	data[index] = value;
}

Array::Array(int n) {
	data = new string[n];
	size = n;
}

void Array::Swap(Array& other) {
	std::swap(data, other.data);
	std::swap(size, other.size);
}

Array::~Array() {
	Clear();
}
