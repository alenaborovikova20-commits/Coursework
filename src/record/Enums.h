#pragma once
#include <cstdint>

enum class TxnType {Purchase = 0, Transfer =1, Withdrawal = 2, Deposit = 3};

enum UserRole {AnyRole = -1, Admin = 0, Operator = 1, Analyst = 2};
