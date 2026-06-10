#include "uicomponents.h"
#include "theme.h"
#include <QPainter>
#include <QPainterPath>
#include <QConicalGradient>
#include <QTimer>
#include <QFileDialog>
#include <QtMath>

namespace UiComponents {

// --- CircularGauge ---
CircularGauge::CircularGauge(const QString &title, const QString &color, QWidget *parent)
    : QWidget(parent), m_title(title), m_color(color) {
    setMinimumSize(170, 170);
    m_animTimer = new QTimer(this);
    m_animTimer->setInterval(16);
    connect(m_animTimer, &QTimer::timeout, this, &CircularGauge::animateStep);
}

void CircularGauge::setValue(double percent) {
    m_value = qBound(0.0, percent, 100.0);
    if (!m_customCenter)
        m_centerText = QString::number(qRound(m_value)) + "%";
    if (!m_animTimer->isActive())
        m_animTimer->start();
    update();
}

void CircularGauge::setCenterText(const QString &text) {
    m_customCenter = true;
    m_centerText = text;
    update();
}

void CircularGauge::setCaption(const QString &text) {
    m_caption = text;
    update();
}

void CircularGauge::setAccent(const QString &color) {
    m_color = color;
    update();
}

void CircularGauge::setDark(bool dark) {
    m_dark = dark;
    update();
}

void CircularGauge::animateStep() {
    const double diff = m_value - m_displayValue;
    if (qAbs(diff) < 0.4) {
        m_displayValue = m_value;
        m_animTimer->stop();
    } else {
        m_displayValue += diff * 0.18;
    }
    update();
}

void CircularGauge::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const int side = qMin(width(), height() - 22);
    const double thickness = side * 0.09;
    const double pad = thickness / 2.0 + 4;
    QRectF rect((width() - side) / 2.0 + pad, pad,
                side - 2 * pad, side - 2 * pad);

    // Track ring.
    QPen track(QColor(m_dark ? "#2c313a" : "#e3e6ea"), thickness, Qt::SolidLine, Qt::FlatCap);
    p.setPen(track);
    p.drawArc(rect, 0, 360 * 16);

    // Value arc (starts at top, sweeps clockwise).
    QColor base(m_color);
    QConicalGradient grad(rect.center(), 90);
    grad.setColorAt(0.0, base.lighter(125));
    grad.setColorAt(1.0, base);
    QPen arc(QBrush(grad), thickness, Qt::SolidLine, Qt::RoundCap);
    p.setPen(arc);
    const int span = -static_cast<int>(m_displayValue / 100.0 * 360 * 16);
    p.drawArc(rect, 90 * 16, span);

    // Centre value.
    p.setPen(QColor(m_dark ? "#f2f4f7" : "#1d2127"));
    QFont vf = font();
    vf.setPointSizeF(side * 0.16);
    vf.setBold(true);
    p.setFont(vf);
    p.drawText(rect, Qt::AlignCenter, m_centerText);

    // Caption inside ring (under value).
    if (!m_caption.isEmpty()) {
        p.setPen(QColor(m_dark ? "#8a92a0" : "#6b7280"));
        QFont cf = font();
        cf.setPointSizeF(side * 0.058);
        p.setFont(cf);
        QRectF capRect = rect;
        capRect.translate(0, side * 0.20);
        p.drawText(capRect, Qt::AlignHCenter | Qt::AlignTop, m_caption);
    }

    // Title beneath the gauge.
    p.setPen(QColor(m_color));
    QFont tf = font();
    tf.setPointSizeF(11);
    tf.setBold(true);
    p.setFont(tf);
    QRectF titleRect(0, height() - 20, width(), 20);
    p.drawText(titleRect, Qt::AlignCenter, m_title.toUpper());
}

// --- RealTimeGraph ---
RealTimeGraph::RealTimeGraph(const QString &title, const QString &yTitle,
                             const QString &color, QWidget *parent)
    : QWidget(parent) {
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_chart = new QChart();
    m_chart->setTitle(title);
    m_chart->legend()->hide();
    m_chart->setBackgroundRoundness(10);
    m_chart->setMargins(QMargins(6, 6, 6, 6));

    m_series = new QLineSeries();
    QPen seriesPen{QColor(color)};
    seriesPen.setWidth(2);
    m_series->setPen(seriesPen);
    m_chart->addSeries(m_series);

    m_axisX = new QValueAxis();
    m_axisX->setRange(0, m_maxPoints);
    m_axisX->setLabelFormat("%d");
    m_axisX->setTitleText("Seconds");
    m_chart->addAxis(m_axisX, Qt::AlignBottom);
    m_series->attachAxis(m_axisX);

    m_axisY = new QValueAxis();
    m_axisY->setRange(0, 100);
    m_axisY->setTitleText(yTitle);
    m_chart->addAxis(m_axisY, Qt::AlignLeft);
    m_series->attachAxis(m_axisY);

    m_chartView = new QChartView(m_chart);
    m_chartView->setRenderHint(QPainter::Antialiasing);
    m_chartView->setMinimumHeight(220);

    layout->addWidget(m_chartView);
    setDark(true);
}

void RealTimeGraph::addDataPoint(double value) {
    m_series->append(m_count, value);
    m_count++;
    if (m_count > m_maxPoints)
        m_axisX->setRange(m_count - m_maxPoints, m_count);
    if (value > m_axisY->max())
        m_axisY->setRange(0, value * 1.2);
}

void RealTimeGraph::clear() {
    m_series->clear();
    m_count = 0;
    m_axisX->setRange(0, m_maxPoints);
    m_axisY->setRange(0, 100);
}

void RealTimeGraph::setDark(bool dark) {
    const QColor bg(dark ? "#21252b" : "#ffffff");
    const QColor text(dark ? "#c8cdd5" : "#333333");
    const QColor grid(dark ? "#2c313a" : "#e3e6ea");
    m_chart->setBackgroundBrush(bg);
    m_chart->setTitleBrush(text);
    for (QValueAxis *axis : {m_axisX, m_axisY}) {
        axis->setLabelsColor(text);
        axis->setTitleBrush(text);
        axis->setGridLineColor(grid);
        axis->setLinePenColor(grid);
    }
    m_chartView->setBackgroundBrush(bg);
}

// --- KeyValueField ---
KeyValueField::KeyValueField(const QString &key, const QString &value, QWidget *parent)
    : QWidget(parent) {
    QHBoxLayout *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_keyEdit = new QLineEdit(key, this);
    m_keyEdit->setPlaceholderText("Key");

    m_valueEdit = new QLineEdit(value, this);
    m_valueEdit->setPlaceholderText("Value");

    m_removeButton = new QPushButton("×", this);
    m_removeButton->setFixedWidth(32);
    m_removeButton->setObjectName("removeFieldButton");

    layout->addWidget(m_keyEdit, 1);
    layout->addWidget(m_valueEdit, 2);
    layout->addWidget(m_removeButton);

    connect(m_removeButton, &QPushButton::clicked, this, &KeyValueField::removed);
}

QString KeyValueField::key() const { return m_keyEdit->text(); }
QString KeyValueField::value() const { return m_valueEdit->text(); }

// --- KeyValueList ---
KeyValueList::KeyValueList(const QString &title, QWidget *parent)
    : QWidget(parent) {
    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    if (!title.isEmpty()) {
        auto *titleLabel = new QLabel(title, this);
        titleLabel->setObjectName("sectionLabel");
        mainLayout->addWidget(titleLabel);
    }

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setMinimumHeight(120);
    scrollArea->setFrameShape(QFrame::NoFrame);

    QWidget *container = new QWidget();
    m_listLayout = new QVBoxLayout(container);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->addStretch();
    scrollArea->setWidget(container);

    mainLayout->addWidget(scrollArea);

    m_addButton = new QPushButton("+ Add", this);
    m_addButton->setObjectName("addFieldButton");
    connect(m_addButton, &QPushButton::clicked, [this]() { addField(); });
    mainLayout->addWidget(m_addButton, 0, Qt::AlignLeft);
}

void KeyValueList::addField(const QString &key, const QString &value) {
    auto *field = new KeyValueField(key, value, this);
    m_listLayout->insertWidget(m_listLayout->count() - 1, field);
    connect(field, &KeyValueField::removed, [field]() { field->deleteLater(); });
}

QMap<QString, QString> KeyValueList::items() const {
    QMap<QString, QString> result;
    for (int i = 0; i < m_listLayout->count(); ++i) {
        if (auto *field = qobject_cast<KeyValueField *>(m_listLayout->itemAt(i)->widget())) {
            if (!field->key().isEmpty())
                result[field->key()] = field->value();
        }
    }
    return result;
}

void KeyValueList::clear() {
    QLayoutItem *child;
    while ((child = m_listLayout->takeAt(0)) != nullptr) {
        if (child->widget())
            child->widget()->deleteLater();
        delete child;
    }
    m_listLayout->addStretch();
}

// --- FileAttachmentField ---
FileAttachmentField::FileAttachmentField(QWidget *parent)
    : QWidget(parent) {
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_fieldEdit = new QLineEdit(this);
    m_fieldEdit->setPlaceholderText("Field name");
    m_fieldEdit->setText("file");

    m_pathEdit = new QLineEdit(this);
    m_pathEdit->setPlaceholderText("No file selected");
    m_pathEdit->setReadOnly(true);

    auto *browse = new QPushButton("Browse…", this);
    browse->setObjectName("addFieldButton");
    auto *remove = new QPushButton("×", this);
    remove->setFixedWidth(32);
    remove->setObjectName("removeFieldButton");

    layout->addWidget(m_fieldEdit, 1);
    layout->addWidget(m_pathEdit, 2);
    layout->addWidget(browse);
    layout->addWidget(remove);

    connect(browse, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, "Choose file to upload");
        if (!path.isEmpty()) m_pathEdit->setText(path);
    });
    connect(remove, &QPushButton::clicked, this, &FileAttachmentField::removed);
}

QString FileAttachmentField::fieldName() const { return m_fieldEdit->text(); }
QString FileAttachmentField::filePath() const { return m_pathEdit->text(); }

// --- FileAttachmentList ---
FileAttachmentList::FileAttachmentList(QWidget *parent)
    : QWidget(parent) {
    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    auto *title = new QLabel("File Attachments", this);
    title->setObjectName("sectionLabel");
    mainLayout->addWidget(title);

    QWidget *container = new QWidget(this);
    m_listLayout = new QVBoxLayout(container);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->addStretch();
    mainLayout->addWidget(container);

    auto *addButton = new QPushButton("+ Add File", this);
    addButton->setObjectName("addFieldButton");
    connect(addButton, &QPushButton::clicked, this, &FileAttachmentList::addAttachment);
    mainLayout->addWidget(addButton, 0, Qt::AlignLeft);
}

void FileAttachmentList::addAttachment() {
    auto *field = new FileAttachmentField(this);
    m_listLayout->insertWidget(m_listLayout->count() - 1, field);
    connect(field, &FileAttachmentField::removed, field, &QObject::deleteLater);
}

QVector<QPair<QString, QString>> FileAttachmentList::items() const {
    QVector<QPair<QString, QString>> result;
    for (int i = 0; i < m_listLayout->count(); ++i) {
        if (auto *field = qobject_cast<FileAttachmentField *>(m_listLayout->itemAt(i)->widget())) {
            if (!field->filePath().isEmpty())
                result.append({field->fieldName(), field->filePath()});
        }
    }
    return result;
}

void FileAttachmentList::clear() {
    QLayoutItem *child;
    while ((child = m_listLayout->takeAt(0)) != nullptr) {
        if (child->widget()) child->widget()->deleteLater();
        delete child;
    }
    m_listLayout->addStretch();
}

// --- MetricCard ---
MetricCard::MetricCard(const QString &title, const QString &initialValue, const QString &color, QWidget *parent)
    : QFrame(parent) {
    setObjectName("card");
    auto *layout = new QVBoxLayout(this);

    m_titleLabel = new QLabel(title.toUpper(), this);
    m_titleLabel->setObjectName("cardTitle");
    m_titleLabel->setAlignment(Qt::AlignCenter);

    m_valueLabel = new QLabel(initialValue, this);
    m_valueLabel->setStyleSheet(QString("color: %1; font-size: 30px; font-weight: 700;").arg(color));
    m_valueLabel->setAlignment(Qt::AlignCenter);

    layout->addWidget(m_titleLabel);
    layout->addWidget(m_valueLabel);
}

void MetricCard::setValue(const QString &value) const {
    m_valueLabel->setText(value);
}

// --- StatCard ---
StatCard::StatCard(const QString &icon, const QString &title,
                   const QString &initialValue, const QString &color, QWidget *parent)
    : QFrame(parent) {
    setObjectName("card");
    auto layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);

    QLabel *iconLabel = new QLabel(icon, this);
    iconLabel->setStyleSheet(QString("font-size: 26px; color: %1;").arg(color));

    QVBoxLayout *textLayout = new QVBoxLayout();
    textLayout->setSpacing(0);
    m_valueLabel = new QLabel(initialValue, this);
    m_valueLabel->setStyleSheet("font-size: 20px; font-weight: 700;");
    QLabel *titleLabel = new QLabel(title.toUpper(), this);
    titleLabel->setObjectName("cardTitle");
    textLayout->addWidget(m_valueLabel);
    textLayout->addWidget(titleLabel);

    layout->addWidget(iconLabel);
    layout->addSpacing(6);
    layout->addLayout(textLayout, 1);
}

void StatCard::setValue(const QString &value) {
    m_valueLabel->setText(value);
}

// --- InfoPanel ---
InfoPanel::InfoPanel(const QString &title, QWidget *parent)
    : QFrame(parent) {
    setObjectName("card");
    auto layout = new QVBoxLayout(this);

    auto titleLabel = new QLabel(title.toUpper(), this);
    titleLabel->setObjectName("panelTitle");
    layout->addWidget(titleLabel);

    m_form = new QFormLayout();
    m_form->setLabelAlignment(Qt::AlignLeft);
    m_form->setHorizontalSpacing(18);
    m_form->setVerticalSpacing(10);
    layout->addLayout(m_form);
    layout->addStretch();
}

QLabel *InfoPanel::addRow(const QString &label, const QString &value) {
    QLabel *key = new QLabel(label, this);
    key->setObjectName("infoKey");
    QLabel *val = new QLabel(value, this);
    val->setObjectName("infoValue");
    val->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_form->addRow(key, val);
    return val;
}

// --- Logo ---
QWidget *createLogoWidget(QWidget *parent) {
    QWidget *logoContainer = new QWidget(parent);
    QHBoxLayout *layout = new QHBoxLayout(logoContainer);
    layout->setContentsMargins(4, 0, 4, 0);

    QLabel *iconLabel = new QLabel(logoContainer);
    iconLabel->setText("⚡");
    iconLabel->setStyleSheet("font-size: 26px;");

    QLabel *textLabel = new QLabel("PERFORMANCE<b>LAB</b>", logoContainer);
    textLabel->setObjectName("logoText");

    layout->addWidget(iconLabel);
    layout->addWidget(textLabel);
    layout->addStretch();

    return logoContainer;
}

} // namespace UiComponents
