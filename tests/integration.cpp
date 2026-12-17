#include "auth/Auth.h"
#include "common/Exceptions.h"
#include "gui/MainWindow.h"
#include "gui/BackupCrypto.h"
#include "record/RecordUtils.h"
#include <QApplication>
#include <QDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QAbstractButton>
#include <QTimer>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <iostream>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

void Check(bool ok){
	if (!ok){
		throw AppError("Проверка не пройдена");
	}
}

template<class Action>
void Denied(Action action){
	try{
		action();
	}catch (const AppError&){
		return;
	}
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

bool Blocked(Database& db){
	PGresult* result = db.Execute("auth/list.sql");
	string state;
	for (int i = 0; i < PQntuples(result); ++i){
		if (string(PQgetvalue(result, i, 0)) == "operator"){
			state = PQgetvalue(result, i, 2);
		}
	}
	PQclear(result);
	Check(state == "да" || state == "нет");
	return state == "да";
}

void ChangeBlock(Database& db, int cancel_step){
	MainWindow window(db, "root1", Admin);
	window.show();
	int step = 0;
	bool valid = true;
	QTimer timer;
	QObject::connect(&timer, &QTimer::timeout, &window, [&](){
		QWidget* widget = QApplication::activeModalWidget();
		if (!widget){
			return;
		}
		++step;
		QInputDialog* input = qobject_cast<QInputDialog*>(widget);
		QMessageBox* box = qobject_cast<QMessageBox*>(widget);
		if (input && step <= 2){
			if (step == 1){
				QStringList items = input->comboBoxItems().filter("operator |");
				valid = items.size() == 1;
				if (valid){
					input->setTextValue(items.first());
				}
			}
			if (!valid || step == cancel_step){
				input->reject();
			}
			else{
				input->accept();
			}
		}else if (box && step == 3 && box->text().contains("operator") && box->button(QMessageBox::Yes)){
			if (cancel_step == 3){
				box->button(QMessageBox::Cancel)->click();
			}
			else if (cancel_step == 4){
				box->close();
			}
			else{
				box->button(QMessageBox::Yes)->click();
			}
		}else{
			valid = false;
			widget->close();
		}
	});
	timer.start(10);
	for (QPushButton* button : window.findChildren<QPushButton*>()){
		if (button->text() == "Роли и блокировка"){
			button->click();
			timer.stop();
			Check(valid && step == (cancel_step == 1 || cancel_step == 2 ? cancel_step : 3));
			return;
		}
	}
	throw AppError("Нет кнопки управления пользователями");
}

int main(int argc, char** argv){
	QApplication app(argc, argv);
	try{
		Database admin, op, analyst, other;
		if (HasUser(admin)){
			throw AppError("Нужна отдельная пустая база");
		}
		string pass = "test.password.16";
		RegisterUser(admin, "root1", pass);
		string login;
		int role = AnyRole;
		QTimer::singleShot(0, [&pass](){
			QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
			if (!dialog){
				return;
			}
			for (QLineEdit* field : dialog->findChildren<QLineEdit*>()){
				if (field->echoMode() == QLineEdit::Password){
					field->setText(QString::fromStdString(pass));
				}
				else{
					field->setText("root1");
				}
			}
			dialog->accept();
		});
		Check(SignIn(admin, nullptr, login, role) && role == Admin && login == "root1");
		RegisterUser(admin, "operator", pass, 1);
		RegisterUser(admin, "analyst", pass, 2);
		RegisterUser(admin, "locked", pass, 1);
		Denied([&](){
			Query(other, "transactions/select");
		});
		for (int i = 0; i < 5; ++i){
			Denied([&](){
				Login(other, "locked", "bad");
			});
		}
		Denied([&](){
			Login(other, "locked", pass);
		});
		Check(Login(op, "operator", pass) == 1 && Login(analyst, "analyst", pass) == 2);
		Denied([&](){
			Query(op, "auth/events");
		});
		Denied([&](){
			Query(op, "transactions/backup");
		});
		Denied([&](){
			RegisterUser(op, "another", pass, 0);
		});
		cout << "Вход, блокировка и разграничение прав - OK" << endl;

		TransactionStore store(op);
		Transaction t = MakeTransaction("77", "12,34", 1);
		Check(t.amount == 1234);
		store.Add(t);
		store.Add(t);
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
		Denied([&](){
			Query(op, "transactions/review_add", {id,"Подозрение снято","test","1"});
		});
		TransactionStore audit(analyst);
		Check(t.NeedsReview());
		audit.Review(t, "На рассмотрении", "сверка");
		Denied([&](){
			Query(analyst, "transactions/review_add", {id,"Подозрение снято","test","1"});
		});
		Transaction current = audit.Find(t.txn_id);
		Check(current.NeedsReview() && current.version == 2);
		audit.Review(current, "Подозрение снято", "проверено");
		Denied([&](){
			store.Edit(t, "старая версия");
		});
		t = store.Find(t.txn_id);
		Check(!t.NeedsReview() && t.version == 3);
		t.amount = 123;
		store.Edit(t, "исправление");
		Check(audit.Find(t.txn_id).NeedsReview());
		string data_json = Query(admin, "transactions/export");
		Check(data_json.find("Ожидает проверки") != string::npos);
		QJsonArray rows = QJsonDocument::fromJson(QByteArray::fromStdString(data_json)).array();
		Check(rows.size() == 3);
		for (const QJsonValue& row : rows){
			QJsonObject item = row.toObject();
			Check(item.size() == 8);
			for (const char* field : {"account","amount","currency","timestamp","type","state","points","rules"}){
				Check(item.contains(field));
			}
		}
		string history = Query(op, "transactions/history", {id});
		Check(!history.empty());
		PGresult* details = op.Execute("transactions/history.sql", 1, &id);
		for (int i = 0; i < PQntuples(details); ++i){
			string info = PQgetvalue(details,i,3);
			Check(info.find("_id") == string::npos && info.find("version") == string::npos);
		}
		PQclear(details);
		PGresult* events = admin.Execute("auth/events.sql");
		for (int i = 0; i < PQntuples(events); ++i){
			Check(string(PQgetvalue(events,i,2)).find('#') == string::npos);
		}
		PQclear(events);
		cout << "Три окна, риск, решения, версии и история - OK" << endl;

		for (int i = 0; i < 5; ++i){
			store.Add(MakeTransaction("88", "2000", 0));
		}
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
		Denied([&](){
			BackupCrypto(encrypted, password, false);
		});
		QByteArray json_copy = EncryptedJsonCopy(data, password);
		QJsonObject copy_doc = QJsonDocument::fromJson(json_copy).object();
		Check(copy_doc.value("format").toString() == "antifraud-encrypted-1");
		Check(copy_doc.size() == 2 && !json_copy.contains("operations"));
		Check(DecryptJsonCopy(copy_doc, password) == data);
		Check(EncryptedJsonCopy(data, password) != json_copy);
		Denied([&](){
			DecryptJsonCopy(copy_doc, QByteArray("wrong.password.16"));
		});
		Denied([&](){
			EncryptedJsonCopy(data, QByteArray("short"));
		});
		QJsonObject damaged = copy_doc;
		QByteArray payload = QByteArray::fromBase64(damaged.value("payload").toString().toLatin1());
		payload[49] = payload.at(49) ^ 1;
		damaged.insert("payload", QString::fromLatin1(payload.toBase64()));
		Denied([&](){
			DecryptJsonCopy(damaged, password);
		});
		damaged.insert("payload", "%%%");
		Denied([&](){
			DecryptJsonCopy(damaged, password);
		});
		data = DecryptJsonCopy(copy_doc, password);
		cout << "Зашифрованная JSON-копия: пароль, целостность и расшифрование - OK" << endl;
		Query(admin, "transactions/delete", {id,"4"});
		Check(Query(admin, "transactions/archive") == id);
		r = admin.Execute("transactions/backup.sql");
		QByteArray archived(PQgetvalue(r,0,0));
		PQclear(r);
		QByteArray archive_copy = EncryptedJsonCopy(archived, password);
		Check(archived.contains("history") && archived.contains("reviews"));
		Denied([&](){
			DecryptJsonCopy(QJsonDocument::fromJson(archived).object(), password);
		});
		Denied([&](){
			DecryptJsonCopy(QJsonDocument::fromJson(QByteArray::fromStdString(data_json)).object(), password);
		});
		Denied([&](){
			Query(admin, "transactions/restore", {data.constData(),mac.c_str()});
		});
		Query(admin, "transactions/unarchive", {id,"5"});
		for (int state = 0; state < 2; ++state){
			for (int step = 1; step <= 4; ++step){
				ChangeBlock(admin, step);
				Check(Blocked(admin) == bool(state));
				if (!state){
					Check(Query(op, "auth/active") == "1");
				}
			}
			ChangeBlock(admin, 0);
			Check(Blocked(admin) != bool(state));
			Denied([&](){
				Query(admin, "auth/block", {"operator",state ? "-2" : "-1"});
			});
			Check(Blocked(admin) != bool(state));
		}
		cout << "Блокировка, разблокировка и отмена - OK" << endl;
		Check(Query(op, "auth/active") == "-1");
		r = admin.Execute("transactions/backup.sql");
		mac = PQgetvalue(r,0,1);
		PQclear(r);
		Denied([&](){
			Query(admin, "transactions/restore", {"{}",mac.c_str()});
		});
		Query(admin, "transactions/restore", {data.constData(),mac.c_str()});
		Check(Query(analyst, "auth/active") == "-1");
		Check(Login(admin, "root1", pass) == 0 && Query(admin, "auth/check") == "0");
		r = admin.Execute("transactions/backup.sql");
		mac = PQgetvalue(r,0,1);
		PQclear(r);
		QByteArray restored = DecryptJsonCopy(QJsonDocument::fromJson(archive_copy).object(), password);
		Check(restored == archived);
		QJsonObject broken = QJsonDocument::fromJson(restored).object();
		broken.insert("mac", "invalid");
		QByteArray broken_data = QJsonDocument(broken).toJson(QJsonDocument::Compact);
		Denied([&](){
			Query(admin, "transactions/restore", {broken_data.constData(),mac.c_str()});
		});
		Denied([&](){
			Query(admin, "transactions/restore", {"[]",mac.c_str()});
		});
		Query(admin, "transactions/restore", {restored.constData(),mac.c_str()});
		Check(Login(admin, "root1", pass) == 0 && Query(admin, "auth/check") == "0");
		Check(Query(admin, "transactions/backup") == archived.toStdString());
		cout << "JSON: архив, история, решения, проверка HMAC и восстановление - OK" << endl;
		Query(admin, "auth/logout");
		Check(Query(admin, "auth/active") == "-1");
		cout << "Архив, HMAC, AES-GCM, восстановление и выход - OK" << endl;
	}catch (const exception& e){
		cerr << e.what() << endl;
		return 1;
	}
}
