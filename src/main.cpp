#include "ui/MainWindow.h"
#include <QApplication>
#include <QPalette>
#include <QColor>
int main(int argc,char** argv){QApplication app(argc,argv);QApplication::setStyle("Fusion");QPalette p;p.setColor(QPalette::Window,QColor("#f5f5f7"));p.setColor(QPalette::WindowText,QColor("#1d1d1f"));p.setColor(QPalette::Base,Qt::white);p.setColor(QPalette::AlternateBase,QColor("#f8f8fa"));p.setColor(QPalette::Text,QColor("#1d1d1f"));p.setColor(QPalette::Button,Qt::white);p.setColor(QPalette::ButtonText,QColor("#1d1d1f"));p.setColor(QPalette::Highlight,QColor("#dbe7ff"));p.setColor(QPalette::HighlightedText,QColor("#1d1d1f"));p.setColor(QPalette::Disabled,QPalette::Text,QColor("#9a9aa0"));app.setPalette(p);uswb::MainWindow window;window.show();return app.exec();}
