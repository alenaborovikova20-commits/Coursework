#include "History.h"

History::History() : table(17, Probe::Double, true) {}

int History::Count(uint64_t account, int64_t timestamp){
	int count = 0;
	HistoryNode* node = (HistoryNode*)table.GetLink(to_string(account));
	while (node != nullptr){
		if (node->timestamp >= timestamp - 600 && node->timestamp <= timestamp){
			++count;
		}
		node = node->next;
	}
	return count;
}

void History::Put(uint64_t account, int64_t timestamp){
	string key = to_string(account);
	HistoryNode* head = (HistoryNode*)table.GetLink(key);
	HistoryNode* node = new HistoryNode{timestamp, head, nodes};
	try {
		table.HPUSH(key, 0, node);
	} catch (...) {
		delete node;
		throw;
	}
	nodes = node;
}

History::~History(){
	while (nodes != nullptr){
		HistoryNode* next = nodes->owned_next;
		delete nodes;
		nodes = next;
	}
}
