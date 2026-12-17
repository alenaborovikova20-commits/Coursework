#include "record/RecordUtils.h"
#include "common/Exceptions.h"
#include "record/Enums.h"
#include <cstring>
#include <ctime>
#include <limits>

const int64_t max_timestamp = 4102444799;

uint64_t ParseUnsigned(const string& field, const string& text, uint64_t max_value){
	if (text.empty()){
		throw InvalidInput(field, "Введите целое число.");
	}

	uint64_t result = 0;
	for (char ch : text){
		if (ch < '0' || ch > '9'){
			throw InvalidInput(field, "Допустимы только цифры.");
		}
		unsigned int digit = ch - '0';
		if (result > max_value / 10 || (result == max_value / 10 && digit > max_value % 10)){
			throw InvalidInput(field, "Число превышает " + to_string(max_value) + ".");
		}
		result = result * 10 + digit;
	}
	return result;
}

uint64_t ParseId(const string& field, const string& text){
	uint64_t id = ParseUnsigned(field, text, numeric_limits<int64_t>::max());
	if (id == 0){
		throw InvalidInput(field, "Номер счёта должен быть больше нуля.");
	}
	return id;
}

bool IsCode(const string& text, size_t max_size){
	if (text.empty() || text.size() > max_size){
		return false;
	}
	for (char ch : text){
		if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
			(ch >= '0' && ch <= '9') || ch == '-' || ch == '_'){
				continue;
			}
		return false;
	}
	return true;
}

int64_t ParseMoney(const string& text){
	const string field = "Сумма";
	size_t point = text.find_first_of(".,");
	string rubles = text.substr(0, point);
	const uint64_t max_amount = numeric_limits<int64_t>::max();
	uint64_t amount = ParseUnsigned(field, rubles, max_amount / 100) * 100;
	if (point != string::npos){
		string fraction = text.substr(point + 1);
		if (fraction.empty() || fraction.size() > 2){
			throw InvalidInput(field, "После разделителя укажите одну или две цифры.");
		}
		uint64_t kopecks = ParseUnsigned(field, fraction, 99);
		if (fraction.size() == 1){
			kopecks *= 10;
		}
		if (kopecks > max_amount - amount){
			throw InvalidInput(field, "Сумма слишком большая.");
		}
		amount += kopecks;
	}
	if (amount == 0){
		throw InvalidInput(field, "Сумма должна быть больше нуля.");
	}
	return amount;
}

Transaction MakeTransaction(const string& account_id, const string& amount, int txn_type){
	Transaction txn{};
	txn.account_id = ParseId("Номер счёта", account_id);
	txn.amount = ParseMoney(amount);
	txn.timestamp = time(nullptr);
	if (txn.timestamp < 1 || txn.timestamp > max_timestamp){
		throw AppError("Не удалось определить время операции.");
	}
	if (txn_type < 0 || txn_type > int(TxnType::Deposit)){
		throw InvalidInput("Тип", "Выберите тип из списка.");
	}
	txn.txn_type = txn_type;
	return txn;
}

string FormatMoney(int64_t amount){
	string fraction = to_string(amount % 100);
	if (fraction.size() == 1){
		fraction = "0" + fraction;
	}
	return to_string(amount / 100) + "." + fraction;
}

string FormatTime(int64_t timestamp){
	time_t value = timestamp;
	tm local{};
	char buffer[32]{};
	if (localtime_r(&value, &local) == nullptr || strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &local) == 0){
		return to_string(timestamp);
	}
	return buffer;
}

const char* TypeName(uint8_t type){
	switch (TxnType(type)){
		case TxnType::Purchase: return "Покупка";
		case TxnType::Transfer: return "Перевод";
		case TxnType::Withdrawal: return "Снятие";
		case TxnType::Deposit: return "Пополнение";
	}
	return "Неизвестный тип";
}
