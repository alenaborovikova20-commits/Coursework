#include "auth/Auth.h"
#include "common/Exceptions.h"
#include "gui/MainWindow.h"
#include "gui/BackupCrypto.h"
#include "record/RecordUtils.h"
#include <QApplication>
#include <QDialog>
#include <QTimer>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <iostream>

void Check(bool ok){
	if (!ok){throw AppError("Проверка не пройдена");}
}

template<class Action>
void Denied(Action action){
	try{action();}catch (const AppError&){return;}
	throw AppError("Ожидался отказ");
}

string Query(Database& db, const string& path, initializer_list<const char*> args = {}){
	PGresult* result = db.Execute(path + ".sql", args.size(), args.begin());
	string value = PQntuples(result) ? PQgetvalue(result, 0, 0) : "";
	PQclear(result);
	return value;
}

void Screen(Database& db, const string& name, int role, const QString& title, int count){
	MainWindow window(db, name, role);
	window.show();
	for (QPushButton* button : window.findChildren<QPushButton*>()){
		if (button->text() == title){
			button->click();
			Check(window.findChild<QTableWidget*>()->rowCount() == count);
			return;
		}
	}
	throw AppError("Нет кнопки журнала");
}

int main(int argc, char** argv){
	QApplication app(argc, argv);
	try{
		Database admin, op, analyst, other;
		if (HasUser(admin)){throw AppError("Нужна отдельная пустая база");}
		string pass = "test.password.16";
		RegisterUser(admin, "root1", pass);
		string login;
		int role = AnyRole;
		QTimer::singleShot(0, [&pass](){
			QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
			if (!dialog){return;}
			for (QLineEdit* field : dialog->findChildren<QLineEdit*>()){
				if (field->echoMode() == QLineEdit::Password){field->setText(QString::fromStdString(pass));}
				else{field->setText("root1");}
			}
			dialog->accept();
		});
		Check(SignIn(admin, nullptr, login, role) && role == Admin && login == "root1");
		RegisterUser(admin, "operator", pass, 1);
		RegisterUser(admin, "analyst", pass, 2);
		RegisterUser(admin, "locked", pass, 1);
		Denied([&](){Query(other, "transactions/select");});
		for (int i = 0; i < 5; ++i){Denied([&](){Login(other, "locked", "bad");});}
		Denied([&](){Login(other, "locked", pass);});
		Check(Login(op, "operator", pass) == 1 && Login(analyst, "analyst", pass) == 2);
		Denied([&](){Query(op, "auth/events");});
		Denied([&](){Query(op, "transactions/backup");});
		Denied([&](){RegisterUser(op, "another", pass, 0);});
		cout << "Вход, блокировка и разграничение прав - OK" << endl;

		TransactionStore store(op);
		Transaction t = MakeTransaction("77", "12,34", 1);
		Check(t.amount == 1234);
		store.Add(t); store.Add(t);
		store.Add(MakeTransaction("77", "100000", 2));
		store.OpenRead();
		Check(store.ReadNext(t) && t.points == 0 && store.ReadNext(t) && store.ReadNext(t) && t.points == 105);
		store.CloseRead();
		string key = to_string(t.txn_id);
		const char* id = key.c_str();
		Screen(admin, "root1", 0, "Журнал и архивирование", 3);
		Screen(op, "operator", 1, "Открыть журнал", 3);
		Screen(analyst, "analyst", 2, "Очередь проверок", 1);
		Check(Query(analyst, "transactions/stats", {"77"}) == "3");
		Denied([&](){Query(op, "transactions/review_add", {id,"Подозрение снято","test","1"});});
		TransactionStore audit(analyst);
		Check(t.NeedsReview());
		audit.Review(t, "На рассмотрении", "сверка");
		Denied([&](){Query(analyst, "transactions/review_add", {id,"Подозрение снято","test","1"});});
		Transaction current = audit.Find(t.txn_id);
		Check(current.NeedsReview() && current.version == 2);
		audit.Review(current, "Подозрение снято", "проверено");
		Denied([&](){store.Edit(t, "старая версия");});
		t = store.Find(t.txn_id);
		Check(!t.NeedsReview() && t.version == 3);
		t.amount = 123;
		store.Edit(t, "исправление");
		Check(audit.Find(t.txn_id).NeedsReview());
		Check(Query(admin, "transactions/export").find("Ожидает проверки") != string::npos);
		Check(!Query(op, "transactions/history", {id}).empty());
		cout << "Три окна, риск, решения, версии и история - OK" << endl;

		for (int i = 0; i < 5; ++i){store.Add(MakeTransaction("88", "2000", 0));}
		store.Add(MakeTransaction("88", "10000", 0));
		store.Add(MakeTransaction("99", "300000", 1));
		store.OpenRead();
		int checked = 0;
		while (store.ReadNext(t)){
			if (t.account_id == 88 && t.amount == 200000 && t.rules[2] == 25){
				Check(t.points == 70 && t.rules[1] == 45);
				++checked;
			}
			if (t.account_id == 88 && t.amount == 1000000){
				Check(t.rules[3] == 35 && t.points == 80);
				++checked;
			}
			if (t.account_id == 99){
				Check(t.rules[0] == 60 && t.rules[4] == 40 && t.points == 100);
				++checked;
			}
		}
		store.CloseRead();
		Check(checked == 5);
		cout << "Пять правил риска и суммирование баллов - OK" << endl;

		PGresult* r = admin.Execute("transactions/backup.sql");
		QByteArray data(PQgetvalue(r,0,0)), password("copy.password.16");
		string mac = PQgetvalue(r,0,1);
		PQclear(r);
		QByteArray encrypted = BackupCrypto(data, password, true);
		Check(BackupCrypto(encrypted, password, false) == data);
		encrypted[49] = encrypted.at(49) ^ 1;
		Denied([&](){BackupCrypto(encrypted, password, false);});
		Query(admin, "transactions/delete", {id,"4"});
		Check(Query(admin, "transactions/archive") == id);
		Denied([&](){Query(admin, "transactions/restore", {data.constData(),mac.c_str()});});
		Query(admin, "transactions/unarchive", {id,"5"});
		Query(admin, "auth/block", {"operator","-1"});
		Check(Query(op, "auth/active") == "-1");
		r = admin.Execute("transactions/backup.sql");
		mac = PQgetvalue(r,0,1);
		PQclear(r);
		Denied([&](){Query(admin, "transactions/restore", {"{}",mac.c_str()});});
		Query(admin, "transactions/restore", {data.constData(),mac.c_str()});
		Check(Query(analyst, "auth/active") == "-1");
		Check(Login(admin, "root1", pass) == 0 && Query(admin, "auth/check") == "0");
		Query(admin, "auth/logout");
		Check(Query(admin, "auth/active") == "-1");
		cout << "Архив, HMAC, AES-GCM, восстановление и выход - OK" << endl;
	}catch (const exception& e){cerr << e.what() << endl; return 1;}
}
