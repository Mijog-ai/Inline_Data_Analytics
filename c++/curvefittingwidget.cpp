#include "curvefittingwidget.h"
#include "mainwindow.h"
#include "leftpanel.h"
#include "rightpanel.h"
#include "axisselection.h"
#include "plotarea.h"
#include "curvefit.h"
#include <QFormLayout>
#include <QEvent>
#include <QMessageBox>

CurveFittingWidget::CurveFittingWidget(QWidget* parent)
    : QGroupBox(parent)
{
    setupUi();
    retranslateUi();
}

void CurveFittingWidget::setupUi()
{
    auto* layout = new QVBoxLayout(this);

    // Fit type selection
    typeLabel = new QLabel(this);
    typeLabel->setStyleSheet("font-weight: bold;");
    layout->addWidget(typeLabel);

    fitType = new QComboBox(this);
    // Note: these identifiers are compared by text and stored in presets,
    // so they are intentionally left untranslated.
    fitType->addItems({"Polynomial", "Exponential"});
    layout->addWidget(fitType);

    // Polynomial degree
    auto* degreeLayout = new QHBoxLayout();
    degreeLabel = new QLabel(this);
    degreeSpinbox = new QSpinBox(this);
    degreeSpinbox->setRange(1, 15);
    degreeSpinbox->setValue(1);
    degreeLayout->addWidget(degreeLabel);
    degreeLayout->addWidget(degreeSpinbox);
    layout->addLayout(degreeLayout);

    // Buttons
    auto* buttonLayout = new QHBoxLayout();

    applyFitButton = new QPushButton(this);
    applyFitButton->setStyleSheet(R"(
        QPushButton {
            background-color: #27ae60;
            color: white;
            border: none;
            padding: 5px 15px;
            border-radius: 3px;
            font-weight: bold;
        }
        QPushButton:hover {
            background-color: #229954;
        }
        QPushButton:pressed {
            background-color: #1e8449;
        }
    )");

    removeFitButton = new QPushButton(this);
    removeFitButton->setStyleSheet(R"(
        QPushButton {
            background-color: #e74c3c;
            color: white;
            border: none;
            padding: 5px 15px;
            border-radius: 3px;
            font-weight: bold;
        }
        QPushButton:hover {
            background-color: #cb4335;
        }
        QPushButton:pressed {
            background-color: #b03a2e;
        }
    )");

    buttonLayout->addWidget(applyFitButton);
    buttonLayout->addWidget(removeFitButton);
    layout->addLayout(buttonLayout);

    setLayout(layout);

    // Connections
    connect(fitType, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &CurveFittingWidget::onFitTypeChanged);
    connect(applyFitButton, &QPushButton::clicked, this, &CurveFittingWidget::onApplyFit);
    connect(removeFitButton, &QPushButton::clicked, this, &CurveFittingWidget::onRemoveFit);

    // Initial state: degree enabled for polynomial
    onFitTypeChanged(0);
}

void CurveFittingWidget::onFitTypeChanged(int index)
{
    // Enable degree spinbox only for polynomial fit
    degreeSpinbox->setEnabled(index == 0); // 0 = Polynomial
}

void CurveFittingWidget::onApplyFit()
{
    auto* mainWin = qobject_cast<MainWindow*>(window());
    if (!mainWin)
        return;

    if (mainWin->filteredDf.isEmpty()) {
        QMessageBox::warning(this, tr("No Data"), tr("Please load data before applying curve fitting."));
        return;
    }

    // Get axis selection
    QString xCol = mainWin->leftPanel->axisSelection->xColumn();
    QStringList yCols = mainWin->leftPanel->axisSelection->yColumns();

    if (xCol.isEmpty() || yCols.isEmpty()) {
        QMessageBox::warning(this, tr("No Selection"), tr("Please select X and Y axis columns first."));
        return;
    }

    // Fit the currently selected partition / branch only.
    DataFrame subset = mainWin->currentSubset();

    // Use first Y column for curve fitting
    QString yCol = yCols.first();
    QVector<double> xData = subset.column(xCol);
    QVector<double> yData = subset.column(yCol);

    if (xData.isEmpty() || yData.isEmpty()) {
        QMessageBox::warning(this, tr("No Data"), tr("Selected columns contain no data."));
        return;
    }

    QString selectedType = fitType->currentText();
    CurveFit::FitResult result;

    if (selectedType == "Polynomial") {
        int degree = degreeSpinbox->value();

        // Warning for high degrees
        if (degree > 9) {
            auto reply = QMessageBox::warning(this, tr("High Degree Warning"),
                tr("Polynomial degree %1 may cause numerical instability and overfitting. "
                        "Continue?").arg(degree),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (reply == QMessageBox::No)
                return;
        }

        result = CurveFit::polynomialFit(xData, yData, degree);
    } else {
        // Exponential fit
        result = CurveFit::exponentialFit(xData, yData);
    }

    // Apply to plot area (active dataset).
    const bool multi = mainWin->datasets.size() > 1;
    QString activeName = (multi && mainWin->activeDataset >= 0
                          && mainWin->activeDataset < mainWin->datasets.size())
        ? mainWin->datasets[mainWin->activeDataset].name : QString();
    mainWin->rightPanel->plotArea->applyCurveFitting(
        xData, yData, result.fitFunction, result.equation, selectedType, xCol, yCol,
        activeName);

    // Collect one summary block per fitted dataset for the result dialog.
    QStringList summaries;
    summaries << (activeName.isEmpty()
        ? tr("%1\nR-squared: %2").arg(result.equation).arg(result.rSquared, 0, 'f', 4)
        : tr("%1:\n%2\nR-squared: %3").arg(activeName, result.equation)
              .arg(result.rSquared, 0, 'f', 4));

    // Fit every other loaded dataset the same way, so curve fitting mirrors
    // across all curves on the plot. Each extra fit is drawn in a darker red.
    for (int k = 0; k < mainWin->datasets.size(); ++k) {
        if (k == mainWin->activeDataset)
            continue;
        DataFrame osub = mainWin->narrowToSelection(
            mainWin->applyCurrentFilter(mainWin->datasets[k].data));
        if (osub.isEmpty() || !osub.hasColumn(xCol) || !osub.hasColumn(yCol))
            continue;
        QVector<double> oX = osub.column(xCol);
        QVector<double> oY = osub.column(yCol);
        if (oX.isEmpty() || oY.isEmpty())
            continue;

        CurveFit::FitResult oRes = (selectedType == "Polynomial")
            ? CurveFit::polynomialFit(oX, oY, degreeSpinbox->value())
            : CurveFit::exponentialFit(oX, oY);

        QColor fitColor = QColor(200, 0, 0).darker(100 + k * 40);
        mainWin->rightPanel->plotArea->addFitCurve(
            oX, oRes.fitFunction, fitColor,
            selectedType + " Fit — " + mainWin->datasets[k].name + ": " + oRes.equation);
        summaries << tr("%1:\n%2\nR-squared: %3").arg(mainWin->datasets[k].name,
            oRes.equation).arg(oRes.rSquared, 0, 'f', 4);
    }

    // Show result with R-squared for every fitted curve
    QMessageBox::information(this, tr("Fit Applied"),
        tr("Applied %1 fit:\n\n%2")
            .arg(selectedType)
            .arg(summaries.join("\n\n")));
}

void CurveFittingWidget::onRemoveFit()
{
    auto* mainWin = qobject_cast<MainWindow*>(window());
    if (mainWin) {
        mainWin->rightPanel->plotArea->removeCurveFitting();
    }
}

void CurveFittingWidget::reset()
{
    fitType->setCurrentIndex(0);
    degreeSpinbox->setValue(1);
}

void CurveFittingWidget::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange)
        retranslateUi();
    QGroupBox::changeEvent(event);
}

void CurveFittingWidget::retranslateUi()
{
    setTitle(tr("Curve Fitting"));
    typeLabel->setText(tr("Fit Type:"));
    fitType->setToolTip(tr("Select curve fitting method"));
    degreeLabel->setText(tr("Polynomial Degree:"));
    degreeSpinbox->setToolTip(tr("Degree of polynomial (1=linear, 2=quadratic, etc.)"));
    applyFitButton->setText(tr("Apply Fit"));
    removeFitButton->setText(tr("Remove Fit"));
}
