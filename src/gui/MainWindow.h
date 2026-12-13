#pragma once
#include "storage/TransactionStore.h"
#include "record/Enums.h"
#include <QMainWindow>
class QTableWidget;
class QBoxLayout;
class QDialog;
class QLabel;
class QPushButton;
class QTimer;
class QEvent;
class QLineEdit;
class QComboBox;
class MainWindow : public QMainWindow{
	public:
		MainWindow(const Database& db, const string& login, int role);
		bool return_to_login = false;
	private:
		void Logout();
		void Verify();
		void Queue();
		void All();
		void Reset();
		QPushButton* Button(QBoxLayout* layout, const QString& title, void (MainWindow::*action)());
		string SaveCopy(const QString& path, const QByteArray& password);
		QTimer* idle = nullptr;
		bool expired = false;
		bool eventFilter(QObject* object, QEvent* event) override;
		TransactionStore store;
		string login;
		int role;
		void Users();
		void Statistics();
		void HistoryView();
		void Archive();
		void BlockUser();
		QLineEdit* account_filter = nullptr;
		void Events();
		void Backup();
		void Restore();
		void Require(int allowed = AnyRole);
		QLabel* journal_title = nullptr;
		QDialog* journal = nullptr;
		QTableWidget* table = nullptr;
		QLineEdit* minimum = nullptr;
		QLineEdit* maximum = nullptr;
		QComboBox* order = nullptr;
		QComboBox* type = nullptr;
		bool suspicious = false;
		void AppendRow(const Transaction& txn);
		void View();
		void Add();
		void Edit();
		void Remove();
		void Analyze();
		void Export();
		bool Input(Transaction& txn, bool edit);
		uint64_t Selected();
		Transaction SelectedTransaction();
};
bool SignIn(const Database& db, QWidget* parent, string& login, int& role);
