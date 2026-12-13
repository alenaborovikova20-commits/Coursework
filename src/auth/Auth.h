#pragma once
#include "storage/Database.h"

bool HasUser(const Database& db);
void RegisterUser(const Database& db, const string& login, const string& password, int role = -1);
int Login(const Database& db, const string& login, const string& password);
