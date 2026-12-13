#include "structures/History.h"
#include <cassert>

int main(){
	for (Probe method : {Probe::Linear, Probe::Double}){
		HashTable table(5, method, true);
		table.HPUSH("7", 1);
		table.HPUSH("2", 2);
		assert(table.Get("7") == 1 && table.Get("2") == 2);
		assert(table.HDEL("7"));
		assert(table.HGET("7") == -1 && table.Get("2") == 2);
		for (int i = 10; i < 1000; ++i) table.HPUSH(to_string(i), i);
		for (int i = 10; i < 1000; ++i) assert(table.Get(to_string(i)) == i);
	}
	History history;
	history.Put(7, 1000);
	history.Put(264, 1000);
	history.Put(7, 1060);
	for (int i = 1000; i < 2000; ++i) history.Put(i, 1100);
	history.Put(7, 1600);
	assert(history.Count(7, 1600) == 3);
	assert(history.Count(7, 1601) == 2);
	assert(history.Count(264, 1600) == 1);
	assert(history.Count(8, 1600) == 0);
}
