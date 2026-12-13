#include "gui/MainWindow.h"
#include "common/Exceptions.h"
#include <QApplication>
#include <QMessageBox>

int main(int argc, char** argv){
	QApplication app(argc, argv);
	app.setApplicationName("Система регистрации и проверки финансовых операций");

	try{
		Database db;
		while (true){
			string login;
			int role = AnyRole;
			if (!SignIn(db, nullptr, login, role)){return 0;}

			MainWindow window(db, login, role);
			window.show();
			int result = app.exec();
			if (!window.return_to_login){
				try{PQclear(db.Execute("auth/logout.sql"));}catch (const AppError&){}
				return result;
			}
		}
	}catch (const AppError& error){
		QMessageBox::critical(nullptr, "Ошибка запуска", QString::fromUtf8(error.what()));
		return 1;
	}
}
