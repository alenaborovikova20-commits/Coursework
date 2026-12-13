#pragma once
#include <cstdint>
#include <string>

struct Transaction{
	uint64_t txn_id;
	uint64_t account_id;
	int64_t amount;
	int64_t timestamp;
	uint8_t txn_type;
	int revision;
	uint64_t version;
	int points;
	int rules[5];
	bool legacy;
	int frequency;
	std::string state;

	bool NeedsReview() const{
		return state == "Ожидает проверки" || state == "На рассмотрении" || state == "Дополнительная проверка";
	}
};
