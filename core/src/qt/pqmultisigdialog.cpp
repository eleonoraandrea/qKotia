// Distributed under the MIT software license, see COPYING.
#include <qt/pqmultisigdialog.h>
#include <qt/walletmodel.h>
#include <interfaces/wallet.h>

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

void ShowPQMultisig(QWidget* parent, WalletModel* model)
{
    const auto tr = [](const char* text) { return QCoreApplication::translate("PQMultisig", text); };
    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Create ML-DSA-44 multisig address — %1").arg(model->getWalletName()));
    QVBoxLayout root(&dialog);
    QLabel note(tr("Creates a post-quantum P2MR multisig address with new ML-DSA-44 keys in this wallet. "
                   "Requires SegWit/P2MR activation and an unlocked wallet. Make a new full backup; "
                   "a recovery phrase does not restore imported multisig addresses."));
    note.setWordWrap(true);
    note.setMinimumWidth(420);
    root.addWidget(&note);
    QFormLayout form;
    QLineEdit label;
    label.setPlaceholderText(tr("Optional label"));
    QSpinBox required, total;
    required.setRange(1, 14);
    required.setValue(2);
    total.setRange(2, 14);
    total.setValue(3);
    QObject::connect(&total, qOverload<int>(&QSpinBox::valueChanged), &required, &QSpinBox::setMaximum);
    form.addRow(tr("Label"), &label);
    form.addRow(tr("Required signatures"), &required);
    form.addRow(tr("Total keys"), &total);
    root.addLayout(&form);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    root.addWidget(&buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    auto unlock = model->requestUnlock();
    if (!unlock.isValid()) return;
    auto result = model->wallet().createPQMultisigAddress(required.value(), total.value(), label.text().trimmed().toStdString());
    if (!result) {
        QMessageBox::critical(parent, tr("PQ multisig"), QString::fromStdString(util::ErrorString(result).translated));
        return;
    }
    QDialog result_dialog(parent);
    result_dialog.setWindowTitle(tr("ML-DSA-44 multisig address created"));
    QVBoxLayout layout(&result_dialog);
    QFormLayout fields;
    QLineEdit address(QString::fromStdString(result->first));
    address.setReadOnly(true);
    address.selectAll();
    auto* copy_address = new QPushButton(tr("Copy"));
    QObject::connect(copy_address, &QPushButton::clicked, &result_dialog, [&] {
        QApplication::clipboard()->setText(address.text());
    });
    QHBoxLayout address_row;
    address_row.addWidget(&address);
    address_row.addWidget(copy_address);
    fields.addRow(tr("Address"), &address_row);
    QPlainTextEdit script(QString::fromStdString(result->second));
    script.setReadOnly(true);
    script.setMaximumHeight(80);
    auto* copy_script = new QPushButton(tr("Copy"));
    QObject::connect(copy_script, &QPushButton::clicked, &result_dialog, [&] {
        QApplication::clipboard()->setText(script.toPlainText());
    });
    QHBoxLayout script_row;
    script_row.addWidget(&script);
    script_row.addWidget(copy_script);
    fields.addRow(tr("Witness script"), &script_row);
    layout.addLayout(&fields);
    layout.addWidget(new QLabel(tr("Back up the complete wallet file before receiving coins on this address.")));
    QDialogButtonBox done(QDialogButtonBox::Close);
    QObject::connect(&done, &QDialogButtonBox::rejected, &result_dialog, &QDialog::accept);
    layout.addWidget(&done);
    result_dialog.exec();
}
