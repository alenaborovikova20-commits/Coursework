#include "gui/MainWindow.h"
#include "common/Exceptions.h"
#include <QApplication>
#include <QFont>
#include <QTranslator>
#include <QLibraryInfo>
#include <QDialog>
#include <QEvent>

#include <QMessageBox>
#include <iostream>
#include <cstring>
#include "Schema.h"

int main(int argc, char** argv){
	if (argc == 2 && strcmp(argv[1], "--schema") == 0){
		cout << schema_sql;
		return cout ? 0 : 1;
	}
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	QApplication app(argc, argv);
	QTranslator russian;
	if (russian.load("qtbase_ru", QApplication::applicationDirPath()) ||
		russian.load("qtbase_ru", QLibraryInfo::path(QLibraryInfo::TranslationsPath))){
		app.installTranslator(&russian);
	}
	app.setStyle("Fusion");
	app.setFont(QFont("DejaVu Sans", 10));
	app.setStyleSheet(R"(
		QMainWindow, QDialog, QMessageBox {background: #e6e3d8;}
		QWidget {color: #263746;}
		QLabel {qproperty-indent: 0;}
		QLabel#heading {font-size: 21px; font-weight: bold; color: #324a60; padding-bottom: 6px;}
		QFrame#menu {background: #324a60;}
		#menu QLabel {color: white;}
		#menu QLabel#user {color: #e6e3d8; padding-bottom: 14px;}
		QPushButton {min-height: 22px; padding: 7px 13px; border: 1px solid #a9a19b;
			background: white; color: #324a60; border-radius: 6px;}
		QPushButton:hover {background: #f5f1eb; border-color: #7a6453;}
		QPushButton:focus {border-color: #7a6453;}
		QPushButton#primary {background: #7a6453; color: white; border-color: #7a6453;}
		QPushButton#primary:hover {background: #614d3e;}
		QPushButton#primary:focus {border-color: #e6e3d8;}
		#menu QPushButton {text-align: left; color: white; background: #3e566b; border-color: #728494;}
		#menu QPushButton:hover, #menu QPushButton:focus {background: #50687c; border-color: #e6e3d8;}
		#menu QPushButton#mainAction {color: #24394b; background: #e6e3d8; border-color: #e6e3d8; font-weight: bold;}
		#menu QPushButton#mainAction:hover, #menu QPushButton#mainAction:focus {background: #fffdf9;}
		#menu QPushButton#logout {background: transparent; border-color: transparent; color: #e6e3d8;}
		#menu QPushButton#logout:hover, #menu QPushButton#logout:focus {border-color: #a9a19b;}
		QPushButton:pressed {padding-top: 8px; padding-bottom: 6px;}
		QLineEdit, QComboBox, QTextEdit {background: white; padding: 7px 9px;
			border: 1px solid #a9a19b; border-radius: 5px; selection-background-color: #324a60; selection-color: white;}
		QLineEdit, QComboBox {min-height: 20px;}
		QComboBox QLineEdit {border: none; padding: 0;}
		QLineEdit:focus, QComboBox:focus, QTextEdit:focus {border: 1px solid #7a6453;}
		QComboBox QAbstractItemView {background: white; selection-background-color: #d5c8bb; selection-color: #24394b;}
		QTableWidget {background: white; alternate-background-color: #f5f3ee; border: 1px solid #a9a19b;
			selection-background-color: #d5c8bb; selection-color: #1c2d3b;}
		QTableWidget::item {padding: 4px 8px;}
		QHeaderView::section {background: #324a60; color: white; padding: 11px 9px; border: none;}
		QLabel#high {color: white; background: #7a6453; padding: 7px; border-radius: 5px; font-weight: bold;}
	)");
	app.setApplicationName("Система регистрации и проверки финансовых операций");

	try{
		Database db;
		while (true){
			string login;
			int role = AnyRole;
			if (!SignIn(db, nullptr, login, role)){
				return 0;
			}

			MainWindow window(db, login, role);
			window.show();
			int result = app.exec();
			if (!window.return_to_login){
				try{
					PQclear(db.Execute("auth/logout.sql"));
				}catch (const AppError&){}
				return result;
			}
		}
	}catch (const AppError& error){
		QMessageBox::critical(nullptr, "Ошибка запуска", QString::fromUtf8(error.what()));
		return 1;
	}
}
