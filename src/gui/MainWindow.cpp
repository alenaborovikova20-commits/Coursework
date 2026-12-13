#include "gui/MainWindow.h"
#include "auth/Auth.h"
#include "common/Exceptions.h"
#include "record/RecordUtils.h"
#include <QGroupBox>
#include <QDateTime>
#include <QHeaderView>
#include <QMessageBox>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QFileDialog>
#include <QSaveFile>
#include <QLabel>
#include <QColor>
#include <QTableWidget>
#include <QPushButton>
#include <QInputDialog>
#include <QTimer>
#include <QApplication>
#include <QFile>
#include <QEvent>
#include <QTextEdit>
#include "BackupCrypto.h"
#include "structures/History.h"

QString Text(const string& text){
	return QString::fromStdString(text).replace(QChar(0x00b7), '-').replace(QChar(0x2013), '-').replace(QChar(0x2014), '-').replace(QChar(0x2116), '#');
}


bool SignIn(const Database& db, QWidget* parent, string& session_login, int& role){
	bool setup = !HasUser(db);
	while (true){
		QDialog dialog(parent);
		dialog.setWindowTitle(setup ? "Создание учётной записи" : "Вход в систему");
		QFormLayout form(&dialog);
		QLineEdit name, password,  repeat;
		name.setText(Text(session_login));
		password.setEchoMode(QLineEdit::Password);
		repeat.setEchoMode(QLineEdit::Password);
		password.setPlaceholderText("От 12 до 128 байт");
		form.addRow("Логин", &name);
		form.addRow("Пароль", &password);
		if (setup){form.addRow("Повтор пароля", &repeat);}

		QPushButton enter(setup ? "Создать" : "Войти"), cancel("Отмена");
		form.addRow(&enter, &cancel);
		QObject::connect(&enter, &QPushButton::clicked, &dialog, &QDialog::accept);
		QObject::connect(&cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
		if (dialog.exec() != QDialog::Accepted){return false;}

		session_login = name.text().trimmed().toStdString();
		string pass = password.text().toStdString();
		try{
			if (!setup){
				role = Login(db, session_login, pass);
				return true;}
			if (password.text() != repeat.text()){throw AppError("Пароли не совпадают.");}

			RegisterUser(db,session_login, pass);
			setup = false;
			QMessageBox::information(parent, "Регистрация", "Учётная запись создана. Выполните вход.");
		}catch (const AppError& error){
			QMessageBox::warning(parent, "Вход в систему", Text(error.what()));
		}
	}
}

MainWindow::MainWindow(const Database& db, const string& login, int role) : store(db), login(login), role(role){
	const char* titles[] = {"Администрирование", "Регистрация операций", "Финансовый мониторинг"};
	if (role < Admin || role > Analyst){throw AuthError();}
	setWindowTitle(titles[role]);
	idle = new QTimer(this);
	idle->setSingleShot(true);
	idle->setInterval(600000);
	connect(idle, &QTimer::timeout, this, &MainWindow::Logout);
	qApp->installEventFilter(this);
	idle->start();
	resize(400, 420);
	QWidget* panel = new QWidget(this);
	setCentralWidget(panel);
	QVBoxLayout* layout = new QVBoxLayout(panel);
	layout->addWidget(new QLabel("Пользователь: " + Text(login), panel));
	QGroupBox* actions = new QGroupBox(panel);
	QVBoxLayout* tools = new QVBoxLayout(actions);
	layout->addWidget(actions);
	if (role == Admin){
		actions->setTitle("Учётные записи и безопасность");
		Button(tools, "Создать пользователя", &MainWindow::Users);
		Button(tools, "Роли и блокировка", &MainWindow::BlockUser);
		Button(tools, "Аудит", &MainWindow::Events);
		Button(tools, "Проверить целостность", &MainWindow::Verify);
		QGroupBox* data = new QGroupBox("Управление данными", panel);
		QVBoxLayout* files = new QVBoxLayout(data);
		layout->addWidget(data);
		Button(files, "Журнал и архивирование", &MainWindow::View);
		Button(files, "Вернуть из архива", &MainWindow::Archive);
		Button(files, "Экспорт JSON", &MainWindow::Export);
		Button(files, "Создать копию", &MainWindow::Backup);
		Button(files, "Восстановить из копии", &MainWindow::Restore);
	}else if (role == Operator){
		actions->setTitle("Работа с операциями");
		Button(tools, "Зарегистрировать операцию", &MainWindow::Add);
		Button(tools, "Открыть журнал", &MainWindow::View);
	}else{
		actions->setTitle("Анализ риска");
		suspicious = true;
		Button(tools, "Очередь проверок", &MainWindow::Queue);
		Button(tools, "Все операции", &MainWindow::All);
		Button(tools, "Статистика и профиль счёта", &MainWindow::Statistics);
	}
	if (role != Admin){
		QFormLayout* filters = new QFormLayout;
		minimum = new QLineEdit(panel);
		maximum = new QLineEdit(panel);
		minimum->setPlaceholderText("Любая");
		maximum->setPlaceholderText("Любая");
		order = new QComboBox(panel);
		order->addItem("По времени: новые сначала");
		order->addItem("По времени: старые сначала");
		order->addItem("По сумме: по возрастанию");
		order->addItem("По сумме: по убыванию");
		type = new QComboBox(panel);
		type->addItem("Все типы");
		for (int i = 0; i < 4; ++i){type->addItem(TypeName(i));}
		account_filter = new QLineEdit(panel);
		filters->addRow("Счёт", account_filter);
		filters->addRow("Сумма от, руб.", minimum);
		filters->addRow("Сумма до, руб.", maximum);
		filters->addRow("Тип операции", type);
		filters->addRow("Сортировка", order);
		layout->addLayout(filters);
		Button(layout, "Сбросить фильтры", &MainWindow::Reset);
	}
	layout->addStretch();
	Button(layout, "Выйти из аккаунта", &MainWindow::Logout);
	QPushButton* quit = new QPushButton("Закрыть программу", panel);
	layout->addWidget(quit);
	connect(quit, &QPushButton::clicked, this, &QMainWindow::close);
	journal = new QDialog(this);
	journal->setWindowTitle("Журнал операций");
	journal->resize(900, 520);
	QVBoxLayout* list = new QVBoxLayout(journal);
	table = new QTableWidget(0, 7, journal);
	const char* names[] = {"Сумма, руб.", "Время UTC", "Тип", "Статус проверки", "Баллы риска", "Счёт", "За 10 мин"};
	for (int i = 0; i < 7; ++i){table->setHorizontalHeaderItem(i, new QTableWidgetItem(names[i]));}
	table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	table->setSelectionBehavior(QAbstractItemView::SelectRows);
	table->setSelectionMode(QAbstractItemView::SingleSelection);
	table->verticalHeader()->hide();
	table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
	list->addWidget(table);
	Button(list, "История изменений и проверок", &MainWindow::HistoryView);
	if (role == Operator){Button(list, "Исправить операцию", &MainWindow::Edit);}
	if (role == Admin){Button(list, "Архивировать операцию", &MainWindow::Remove);}
	if (role == Analyst){Button(list, "Карточка и решение", &MainWindow::Analyze);}
	QTimer* check = new QTimer(this);
	connect(check, &QTimer::timeout, this, [this](){
		try{Require();}catch (const AppError&){if (!expired){Logout();}}
	});
	check->start(30000);
}


void MainWindow::Button(QVBoxLayout* layout, const QString& title, void (MainWindow::*action)()){
	QPushButton* button = new QPushButton(title);
	layout->addWidget(button);
	connect(button, &QPushButton::clicked, this, action);
}

void MainWindow::Queue(){suspicious = true; View();}
void MainWindow::All(){suspicious = false; View();}
void MainWindow::Reset(){
	minimum->clear(); maximum->clear(); account_filter->clear();
	type->setCurrentIndex(0); order->setCurrentIndex(0);
}


class MoneyItem : public QTableWidgetItem{
	public:
		MoneyItem(int64_t amount) : QTableWidgetItem(Text(FormatMoney(amount))){setData(Qt::UserRole + 1, qlonglong(amount));}
		bool operator<(const QTableWidgetItem& other) const override{
			return data(Qt::UserRole + 1).toLongLong() < other.data(Qt::UserRole + 1).toLongLong();
		}
};

void MainWindow::AppendRow(const Transaction& txn){
	int row = table->rowCount();
	table->insertRow(row);
	QTableWidgetItem* money = new MoneyItem(txn.amount);
	money->setData(Qt::UserRole, qulonglong(txn.txn_id));
	money->setData(Qt::UserRole + 2, qulonglong(txn.version));


	table->setItem(row, 0, money);
	table->setItem(row, 1, new QTableWidgetItem(Text(FormatTime(txn.timestamp))));
	table->setItem(row, 2, new QTableWidgetItem(TypeName(txn.txn_type)));
	table->setItem(row, 3, new QTableWidgetItem(Text(txn.state)));
	table->setItem(row, 4, new QTableWidgetItem(QString::number(txn.points)));
	table->setItem(row, 5, new QTableWidgetItem(QString::number(qulonglong(txn.account_id))));
	table->setItem(row, 6, new QTableWidgetItem(QString::number(txn.frequency)));
	if (txn.points >= 100){table->item(row, 4)->setBackground(QColor("#ffdddd"));}
}

void MainWindow::View(){
	try{
		Require(suspicious ? Analyst : AnyRole);
		int64_t low = 0, high = INT64_MAX;
		int kind = 0,  index = 0;
		uint64_t account = 0;
		if (role != Admin){
			string number = account_filter->text().trimmed().toStdString();
			if (!number.empty()){account = ParseId("Счёт", number);}
			string from = minimum->text().trimmed().toStdString();
			string to = maximum->text().trimmed().toStdString();
			if (!from.empty() && from != "0"){low = ParseMoney(from);}
			if (!to.empty()){high = ParseMoney(to);}
			if (low > high){throw AppError("Неверный диапазон сумм.");}
			kind = type->currentIndex();
			index = order->currentIndex();
		}
		table->setRowCount(0);
		History history;
		store.OpenRead();
		Transaction txn{};
		while (store.ReadNext(txn)){
			history.Put(txn.account_id, txn.timestamp);
			txn.frequency = history.Count(txn.account_id, txn.timestamp);
			if (suspicious && !txn.NeedsReview()){continue;}
			if (account && account != txn.account_id){continue;}
			if (txn.amount < low || txn.amount > high){continue;}
			if (kind && txn.txn_type != kind - 1){continue;}
			AppendRow(txn);
		}
		store.CloseRead();
		int column = index < 2 ? 1 : 0;
		bool ascending = index == 1 || index == 2;
		table->sortItems(column, ascending ? Qt::AscendingOrder : Qt::DescendingOrder);
		journal->setWindowTitle(suspicious ? "Очередь проверок" : "Журнал операций");
		table->resizeColumnsToContents();
		table->horizontalHeader()->setStretchLastSection(true);
		journal->show(); journal->raise();
		if (!table->rowCount()){QMessageBox::information(journal, "Журнал", "Совпадений нет.");}
	}catch (const AppError& error){store.CloseRead(); QMessageBox::warning(this, "Журнал", Text(error.what()));}
}

bool MainWindow::Input(Transaction& txn, bool edit){
	QDialog dialog(this);
	dialog.setWindowTitle(edit ? "Изменение операции" : "Новая операция");
	QFormLayout layout(&dialog);
	QLineEdit account, amount;
	QComboBox kind;
	for (int i=0; i<4; ++i){kind.addItem(TypeName(i));}
	layout.addRow("Номер счёта", &account);
	layout.addRow("Сумма, руб.", &amount);
	layout.addRow("Тип", &kind);
	if (edit){
		account.setText(Text(to_string(txn.account_id)));
		amount.setText(Text(FormatMoney(txn.amount)));
		kind.setCurrentIndex(txn.txn_type);
	}

	QPushButton save("Сохранить"), cancel("Отмена");
	layout.addRow(&save, &cancel);
	connect(&save, &QPushButton::clicked, &dialog, &QDialog::accept);
	connect(&cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
	while (dialog.exec() == QDialog::Accepted){
		try{
			Transaction value = MakeTransaction(account.text().toStdString(), amount.text().toStdString(), kind.currentIndex());
			if (edit){
				txn.account_id = value.account_id;
				txn.amount = value.amount;
				txn.txn_type = value.txn_type;
			}else{txn = value;}
			return true;
		}catch (const AppError& error){QMessageBox::warning(&dialog, "Ввод", Text(error.what()));}
	}
	return false;
}

uint64_t MainWindow::Selected(){
	int row=table->currentRow();
	if (row < 0){throw AppError("Выберите операцию в журнале.");}
	return table->item(row, 0)->data(Qt::UserRole).toULongLong();
}

Transaction MainWindow::SelectedTransaction(){
	Transaction txn = store.Find(Selected());
	QTableWidgetItem* item = table->item(table->currentRow(), 0);
	if (txn.version != item->data(Qt::UserRole + 2).toULongLong()){
		View();
		throw AppError("Запись изменилась. Журнал обновлён.");
	}
	return txn;
}

void MainWindow::Add(){
	try{
		Require(Operator);
		Transaction txn{};
		if (!Input(txn, false)){return;}
		Require(Operator);
		store.Add(txn);
		View();
	}catch (const AppError& error){QMessageBox::warning(this, "Добавление", Text(error.what()));}
}

void MainWindow::Edit(){
	try{
		Require(Operator);
		Transaction txn = SelectedTransaction();
		if (!Input(txn, true)){return;}
		QString reason = QInputDialog::getText(this, "Изменение", "Причина исправления").trimmed();
		if (reason.isEmpty()){return;}
		Require(Operator);
		store.Edit(txn, reason.toStdString());
		View();
	}catch (const AppError& error){QMessageBox::warning(this, "Изменение", Text(error.what()));}
}

void MainWindow::Remove(){
	try{
		Require(Admin);
		Transaction txn = SelectedTransaction();
		if (QMessageBox::question(journal, "Архив", "Архивировать выбранную операцию?") == QMessageBox::Yes){
			Require(Admin); store.Remove(txn); View();
		}
	}catch (const AppError& error){QMessageBox::warning(this, "Архив", Text(error.what()));}
}

void MainWindow::Analyze(){
	try{
		Require(Analyst);
		Transaction txn = SelectedTransaction();
		const char* reasons[] = {"Сумма от 100000 руб.", "От 3 операций за 10 минут",
			"От 3 одинаковых сумм за час", "От 10000 руб. и минимум в 5 раз больше средней суммы за 30 дней",
			"Оборот от 300000 руб. за день (UTC)"};
		QDialog dialog(journal);
		dialog.resize(560, 420);
		dialog.setWindowTitle("Рассмотрение операции");
		QFormLayout layout(&dialog);
		layout.addRow("Счёт", new QLabel(Text(to_string(txn.account_id))));
		layout.addRow("Сумма", new QLabel(Text(FormatMoney(txn.amount)) + " руб."));
		layout.addRow("Время UTC", new QLabel(Text(FormatTime(txn.timestamp))));
		layout.addRow("Статус", new QLabel(Text(txn.state)));
		QString details;
		for (int i = 0; i < 5; ++i){
			if (txn.rules[i]){details += QString("%1 (+%2)\n").arg(reasons[i]).arg(txn.rules[i]);}
		}
		if (details.isEmpty()){details = "Правила не сработали";}
		QLabel* risk = new QLabel(details.trimmed());
		risk->setWordWrap(true);
		layout.addRow("Причины риска", risk);
		layout.addRow("Баллы", new QLabel(QString::number(txn.points)));
		if (txn.legacy){layout.addRow(new QLabel("Оценка по прежним двум правилам"));}
		if (txn.revision > 1){layout.addRow(new QLabel("Повторная проверка после исправления"));}
		if (txn.points >= 100){layout.addRow(new QLabel("Высокий риск"));}
		if (!txn.NeedsReview()){dialog.exec(); return;}

		QComboBox decision;
		decision.addItems({"На рассмотрении", "Дополнительная проверка", "Подозрение снято", "Подозрение подтверждено"});
		QTextEdit comment;
		layout.addRow("Решение", &decision);
		layout.addRow("Обоснование", &comment);
		QPushButton save("Сохранить");
		layout.addRow(&save);
		connect(&save, &QPushButton::clicked, &dialog, &QDialog::accept);
		if (dialog.exec() != QDialog::Accepted){return;}
		Require(Analyst);
		string reason = comment.toPlainText().trimmed().toStdString();
		if (reason.empty()){throw AppError("Укажите обоснование.");}
		store.Review(txn, decision.currentText().toStdString(), reason);
		View();
	}catch (const AppError& error){store.CloseRead(); QMessageBox::warning(this, "Проверка", Text(error.what()));}
}
void SaveFile(const QString& path, const QByteArray& data){
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly)){throw AppError("Не удалось открыть файл.");}
	if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)){
		throw AppError("Не удалось ограничить доступ к файлу.");
	}
	if (file.write(data) != data.size() || !file.commit()){throw AppError("Не удалось сохранить файл.");}
}

void MainWindow::Export(){
	try{
		Require(Admin);
		QString path = QFileDialog::getSaveFileName(this, "Экспорт журнала", "/exports/journal.json", "JSON (*.json)");
		if (path.isEmpty()){return;}
		Require(Admin);
		SaveFile(path, QByteArray::fromStdString(store.Export()));
		QMessageBox::information(this, "Экспорт", "Журнал сохранён. Файл содержит конфиденциальные данные.");
	}catch (const AppError& error){QMessageBox::warning(this, "Экспорт", Text(error.what()));}
}

bool MainWindow::eventFilter(QObject* object, QEvent* event){
	if (!expired && (event->type() == QEvent::KeyPress || event->type() == QEvent::MouseButtonPress)){idle->start();}
	return QMainWindow::eventFilter(object, event);
}

void MainWindow::Require(int allowed){
	if (expired){throw AppError("Сеанс завершён.");}
	PGresult* active = store.db.Execute("auth/active.sql");
	bool valid = PQntuples(active) == 1 && atoi(PQgetvalue(active,0,0)) == role;
	PQclear(active);
	if (!valid){Logout(); throw AppError("Учётная запись заблокирована или роль изменена.");}
	if (allowed != AnyRole && role != allowed){throw AppError("Недостаточно полномочий.");}
}

void MainWindow::Users(){
	try{
		Require(Admin);
		QDialog dialog(this);
		dialog.setWindowTitle("Новая учётная запись");
		QFormLayout layout(&dialog);
		QLineEdit name, password;
		password.setEchoMode(QLineEdit::Password);
		QComboBox roles;
		roles.addItem("Администратор"); roles.addItem("Оператор"); roles.addItem("Аналитик");
		layout.addRow("Логин", &name); layout.addRow("Пароль", &password); layout.addRow("Роль", &roles);
		QPushButton save("Создать"); layout.addRow(&save);
		connect(&save, &QPushButton::clicked, &dialog, &QDialog::accept);
		if (dialog.exec() != QDialog::Accepted){return;}
		Require(Admin);
		RegisterUser(store.db, name.text().toStdString(), password.text().toStdString(), roles.currentIndex());
	}catch (const AppError& error){QMessageBox::warning(this, "Пользователи", Text(error.what()));}
}

void MainWindow::Events(){
	try{
		Require(Admin);
		QDialog dialog(this); dialog.setWindowTitle("Журнал безопасности"); dialog.resize(750, 450);
		QVBoxLayout layout(&dialog);
		QTableWidget events(0, 3); layout.addWidget(&events);
		events.setHorizontalHeaderLabels({"Время", "Логин", "Событие"});
		events.setEditTriggers(QAbstractItemView::NoEditTriggers);
		events.horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
		PGresult* result = store.db.Execute("auth/events.sql");
		for (int i = 0; i < PQntuples(result); ++i){
			events.insertRow(i);
			for (int j = 0; j < 3; ++j){events.setItem(i,j,new QTableWidgetItem(Text(PQgetvalue(result,i,j))));}
		}
		PQclear(result);
		dialog.exec();
	}catch (const AppError& error){QMessageBox::warning(this, "Журнал", Text(error.what()));}
}

void MainWindow::Verify(){
	try{
		Require(Admin);
		PGresult* result = store.db.Execute("auth/check.sql");
		QString count = Text(PQgetvalue(result, 0, 0));
		PQclear(result);
		QMessageBox::information(this, "Целостность операций и аудита", "Записей с неверным HMAC - " + count);
	}catch (const AppError& e){QMessageBox::warning(this, "Проверка", Text(e.what()));}
}

string MainWindow::SaveCopy(const QString& path, const QByteArray& password){
	Require(Admin);
	PGresult* result = store.db.Execute("transactions/backup.sql");
	QByteArray data(PQgetvalue(result, 0, 0));
	string mac = PQgetvalue(result, 0, 1);
	PQclear(result);
	SaveFile(path, BackupCrypto(data, password, true));
	return mac;
}

void MainWindow::Backup(){
	try{
		Require(Admin);
		QString path = QFileDialog::getSaveFileName(this, "Операции и история", "/exports/database.afb", "Копия (*.afb)");
		if (path.isEmpty()){return;}
		QByteArray password = QInputDialog::getText(this, "Шифрование", "Пароль копии (12-128 байт)", QLineEdit::Password).toUtf8();
		if (password.isEmpty()){return;}
		SaveCopy(path, password);
		QMessageBox::information(this, "Копирование", "Копия сохранена.");
	}catch (const AppError& e){QMessageBox::warning(this, "Копирование", Text(e.what()));}
}

void MainWindow::Restore(){
	try{
		Require(Admin);
		QString path = QFileDialog::getOpenFileName(this, "Восстановление", "/exports", "Копия (*.afb)");
		if (path.isEmpty()){return;}
		QByteArray password = QInputDialog::getText(this, "Восстановление", "Пароль копии", QLineEdit::Password).toUtf8();
		if (password.isEmpty()){return;}
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly) || file.size() > copy_limit){throw AppError("Не удалось прочитать копию.");}
		QByteArray data = BackupCrypto(file.readAll(), password, false);
		if (QMessageBox::question(this, "Восстановление", "Заменить операции и историю? Пользователи и аудит сохранятся. Страховочная копия получит тот же пароль.") != QMessageBox::Yes){return;}
		QString safe = "/exports/before-" + QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz") + ".afb";
		string mac = SaveCopy(safe, password);
		const char* values[] = {data.constData(), mac.c_str()};
		PQclear(store.db.Execute("transactions/restore.sql", 2, values));
		QMessageBox::information(this, "Готово", "Страховочная копия - " + safe);
		Logout();
	}catch (const AppError& e){QMessageBox::warning(this, "Восстановление", Text(e.what()));}
}

void MainWindow::Logout(){
	expired = true;
	return_to_login = true;
	idle->stop();
	try{PQclear(store.db.Execute("auth/logout.sql"));}catch (const AppError&){}
	for (QWidget* widget : QApplication::topLevelWidgets()){
		if (widget != this && isAncestorOf(widget)){widget->close();}
	}
	close();
	QApplication::exit(0);
}

void MainWindow::Statistics(){
	try{
		Require(Analyst);
		bool ok = false;
		string account = QInputDialog::getText(this, "Статистика", "Счёт (пусто - все счета)",
			QLineEdit::Normal, "", &ok).trimmed().toStdString();
		if (!ok){return;}
		Require(Analyst);
		if (!account.empty()){ParseId("Счёт", account);}
		const char* values[] = {account.c_str()};
		PGresult* r = store.db.Execute("transactions/stats.sql", 1, values);
		QString text = QString("Операций: %1\nСумма, руб.: %2\nКрупных операций: %3\nВысокий риск: %4\nПодтверждено: %5")
			.arg(Text(PQgetvalue(r,0,0)), Text(PQgetvalue(r,0,1)), Text(PQgetvalue(r,0,2)),
				Text(PQgetvalue(r,0,3)), Text(PQgetvalue(r,0,4)));
		PQclear(r);
		QMessageBox::information(this, "Финансовая активность", text);
	}catch (const AppError& e){QMessageBox::warning(this, "Статистика", Text(e.what()));}
}

void MainWindow::HistoryView(){
	try{
		Require();
		string id = to_string(Selected());
		const char* values[] = {id.c_str()};
		PGresult* r = store.db.Execute("transactions/history.sql", 1, values);
		QDialog dialog(journal);
		dialog.resize(850, 450);
		dialog.setWindowTitle("История операции #" + Text(id));
		QVBoxLayout layout(&dialog);
		QTextEdit text;
		text.setReadOnly(true);
		layout.addWidget(&text);
		QString lines;
		for (int i = 0; i < PQntuples(r); ++i){
			for (int j = 0; j < 4; ++j){lines += Text(PQgetvalue(r,i,j)) + "\n";}
			lines += "\n";
		}
		text.setPlainText(lines);
		PQclear(r);
		dialog.exec();
	}catch (const AppError& e){QMessageBox::warning(this, "История", Text(e.what()));}
}

void MainWindow::BlockUser(){
	try{
		Require(Admin);
		PGresult* r = store.db.Execute("auth/list.sql");
		QStringList names, labels;
		for (int i = 0; i < PQntuples(r); ++i){
			string name = PQgetvalue(r,i,0);
			if (name == login){continue;}
			names << Text(name);
			labels << Text(name) + " | " + Text(PQgetvalue(r,i,1)) + " | блокировка: " + Text(PQgetvalue(r,i,2));
		}
		PQclear(r);
		if (names.isEmpty()){QMessageBox::information(this, "Пользователи", "Нет других пользователей."); return;}
		QString choice = QInputDialog::getItem(this, "Пользователи", "Учётная запись", labels, 0, false);
		if (choice.isEmpty()){return;}
		QStringList actions = {"Изменить блокировку", "Назначить администратором", "Назначить оператором", "Назначить аналитиком"};
		QString action = QInputDialog::getItem(this, "Пользователи", "Действие", actions, 0, false);
		if (action.isEmpty()){return;}
		Require(Admin);
		string name = names.at(labels.indexOf(choice)).toStdString(), role_id = to_string(actions.indexOf(action)-1);
		const char* values[] = {name.c_str(), role_id.c_str()};
		PQclear(store.db.Execute("auth/block.sql", 2, values));
	}catch (const AppError& e){QMessageBox::warning(this, "Пользователи", Text(e.what()));}
}



void MainWindow::Archive(){
	try{
		Require(Admin);
		PGresult* r = store.db.Execute("transactions/archive.sql");
		QStringList ids, labels, versions;
		for (int i = 0; i < PQntuples(r); ++i){
			ids << Text(PQgetvalue(r,i,0));
			versions << Text(PQgetvalue(r,i,3));
			labels << QString("#%1 - Счёт %2 - %3 руб.").arg(ids.last(), Text(PQgetvalue(r,i,1)), Text(FormatMoney(stoll(PQgetvalue(r,i,2)))));
		}
		PQclear(r);
		if (ids.isEmpty()){QMessageBox::information(this, "Архив", "Архив пуст"); return;}
		QString choice = QInputDialog::getItem(this, "Архив", "Восстановить запись", labels, 0, false);
		if (choice.isEmpty()){return;}
		Require(Admin);
		int i = labels.indexOf(choice);
		string id = ids.at(i).toStdString(), version = versions.at(i).toStdString();
		const char* values[] = {id.c_str(), version.c_str()};
		PQclear(store.db.Execute("transactions/unarchive.sql", 2, values));
		View();
	}catch (const AppError& e){QMessageBox::warning(this, "Архив", Text(e.what()));}
}
