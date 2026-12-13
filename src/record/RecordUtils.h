#pragma once
#include <cstdint>
#include <string>
#include "record/Transaction.h"

using namespace std;

uint64_t ParseUnsigned(const string& field, const string& text, uint64_t max_value);
int64_t ParseMoney(const string& text);
uint64_t ParseId(const string& field, const string& text);
bool IsCode(const string& text, size_t max_size);
Transaction MakeTransaction(const string& account_id, const string& amount, int txn_type);
string FormatMoney(int64_t amount);
string FormatTime(int64_t timestamp);
const char* TypeName(uint8_t type);
