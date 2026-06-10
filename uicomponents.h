#ifndef UICOMPONENTS_H
#define UICOMPONENTS_H

#include <QWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QLabel>
#include <QScrollArea>
#include <QMap>
#include <QVector>
#include <QPair>
#include <QGroupBox>
#include <QFrame>
#include <QChartView>
#include <QLineSeries>
#include <QValueAxis>
#include <QChart>

namespace UiComponents {

// A Stacer-style animated ring gauge (0-100%) with a value + caption in the centre.
class CircularGauge : public QWidget {
    Q_OBJECT
public:
    explicit CircularGauge(const QString &title, const QString &color, QWidget *parent = nullptr);
    void setValue(double percent);            // animates the ring towards percent
    void setCenterText(const QString &text);  // overrides the big centre text
    void setCaption(const QString &text);     // small line under the value
    void setAccent(const QString &color);
    void setDark(bool dark);
    [[nodiscard]]QSize sizeHint() const override { return {190, 190}; }

protected:
    void paintEvent(QPaintEvent *event) override;

private slots:
    void animateStep();

private:
    QString m_title;
    QString m_color;
    QString m_centerText;
    QString m_caption;
    double m_value = 0.0;
    double m_displayValue = 0.0;
    bool m_dark = true;
    bool m_customCenter = false;
    QTimer *m_animTimer;
};

// Real-time line chart used on the Metrics page.
class RealTimeGraph : public QWidget {
    Q_OBJECT
public:
    explicit RealTimeGraph(const QString &title, const QString &yTitle,
                           const QString &color, QWidget *parent = nullptr);
    void addDataPoint(double value);
    void clear();
    void setDark(bool dark);

private:
    QChart *m_chart;
    QChartView *m_chartView;
    QLineSeries *m_series;
    QValueAxis *m_axisX;
    QValueAxis *m_axisY;
    int m_maxPoints = 60;
    int m_count = 0;
};

class KeyValueField : public QWidget {
    Q_OBJECT
public:
    explicit KeyValueField(const QString &key = "", const QString &value = "", QWidget *parent = nullptr);
    [[nodiscard]]QString key() const;
    [[nodiscard]]QString value() const;

signals:
    void removed();

private:
    QLineEdit *m_keyEdit;
    QLineEdit *m_valueEdit;
    QPushButton *m_removeButton;
};

class KeyValueList : public QWidget {
    Q_OBJECT
public:
    explicit KeyValueList(const QString &title, QWidget *parent = nullptr);
    void addField(const QString &key = "", const QString &value = "");
    [[nodiscard]]QMap<QString, QString> items() const;
    void clear();

private:
    QVBoxLayout *m_listLayout;
    QPushButton *m_addButton;
};

// One file attachment row: form field name + chosen file path + Browse/remove.
class FileAttachmentField : public QWidget {
    Q_OBJECT
public:
    explicit FileAttachmentField(QWidget *parent = nullptr);
    [[nodiscard]] QString fieldName() const;
    [[nodiscard]] QString filePath() const;

signals:
    void removed();

private:
    QLineEdit *m_fieldEdit;
    QLineEdit *m_pathEdit;
};

// List of file attachments for multipart/form-data uploads.
class FileAttachmentList : public QWidget {
    Q_OBJECT
public:
    explicit FileAttachmentList(QWidget *parent = nullptr);
    void addAttachment();
    [[nodiscard]] QVector<QPair<QString, QString>> items() const; // {fieldName, filePath}
    void clear();

private:
    QVBoxLayout *m_listLayout;
};

// Large coloured metric readout used on the Metrics page.
class MetricCard : public QFrame {
    Q_OBJECT
public:
    explicit MetricCard(const QString &title, const QString &initialValue, const QString &color, QWidget *parent = nullptr);
    void setValue(const QString &value) const;

private:
    QLabel *m_valueLabel;
    QLabel *m_titleLabel;
};

// Compact icon + value + caption card used on the Dashboard.
class StatCard : public QFrame {
    Q_OBJECT
public:
    explicit StatCard(const QString &icon, const QString &title,
                      const QString &initialValue, const QString &color, QWidget *parent = nullptr);
    void setValue(const QString &value);

private:
    QLabel *m_valueLabel;
};

// Titled card holding label/value rows (e.g. System Information).
class InfoPanel : public QFrame {
    Q_OBJECT
public:
    explicit InfoPanel(const QString &title, QWidget *parent = nullptr);
    QLabel *addRow(const QString &label, const QString &value);

private:
    QFormLayout *m_form;
};

QWidget *createLogoWidget(QWidget *parent = nullptr);

} // namespace UiComponents

#endif // UICOMPONENTS_H
