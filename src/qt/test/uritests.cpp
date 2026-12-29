// Copyright (c) 2009-2018 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/test/uritests.h>

#include <key_io.h>
#include <qt/bitcoinaddressvalidator.h>
#include <qt/guiutil.h>
#include <qt/walletmodel.h>

#include <QUrl>

void URITests::uriTests()
{
    SendCoinsRecipient rv;
    QUrl uri;
    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?req-dontexist="));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?dontexist="));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 0);

    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?label=Wikipedia Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK"));
    QVERIFY(rv.label == QString("Wikipedia Example Address"));
    QVERIFY(rv.amount == 0);

    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?amount=0.001"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 100000);

    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?amount=1.001"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 100100000);

    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?amount=100&label=Wikipedia Example"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK"));
    QVERIFY(rv.amount == 10000000000LL);
    QVERIFY(rv.label == QString("Wikipedia Example"));

    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?message=Wikipedia Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK"));
    QVERIFY(rv.label == QString());

    QVERIFY(GUIUtil::parseBitcoinURI("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?message=Wikipedia Example Address", &rv));
    QVERIFY(rv.address == QString("BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK"));
    QVERIFY(rv.label == QString());

    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?req-message=Wikipedia Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));

    // Commas in amounts are not allowed.
    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?amount=1,000&label=Wikipedia Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?amount=1,000.0&label=Wikipedia Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    // There are two amount specifications. The last value wins.
    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?amount=100&amount=200&label=Wikipedia Example"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK"));
    QVERIFY(rv.amount == 20000000000LL);
    QVERIFY(rv.label == QString("Wikipedia Example"));

    // The first amount value is correct. However, the second amount value is not valid. Hence, the URI is not valid.
    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?amount=100&amount=1,000&label=Wikipedia Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    // Test label containing a question mark ('?').
    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?amount=100&label=?"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK"));
    QVERIFY(rv.amount == 10000000000LL);
    QVERIFY(rv.label == QString("?"));

    // Escape sequences are not supported.
    uri.setUrl(QString("kotia:BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK?amount=100&label=%3F"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("BFRHgd6CphfW7W7sfE6ui7kmrusYSgEmzK"));
    QVERIFY(rv.amount == 10000000000LL);
    QVERIFY(rv.label == QString("%3F"));

    // An address in the second spelling. Its prefix is the scheme of the link at the same time.
    uri.setUrl(QString("kotia:qr5r5y50343wecezfuaml5xmdlqxarhy8geqxmxyeg?amount=1.5"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(IsValidDestinationString(rv.address.toStdString()));
    QVERIFY(rv.amount == 150000000LL);
}

void URITests::addressEntryTests()
{
    const BitcoinAddressEntryValidator validator{nullptr};
    int pos{0};
    for (QString text : {"TvUiKcwZpFJ86E6FwNVBAbdCS43uatuQax", " TvUiKcwZ\n", "kot", "KOTREG", "kotreg:", "KOTREG:QR5R5Y", "kotreg:qr5r5y50343wecezfuaml5xmdlqxarhy8geqxmxyeg"}) {
        QVERIFY2(validator.validate(text, pos) == QValidator::Acceptable, qPrintable(text));
    }
    for (QString text : {"TvUiKcwZ:", "kotia:", "kotreg::", "kotreg:qr5r5y/", "KOTREG:IO", "TvUiOI"}) {
        QVERIFY2(validator.validate(text, pos) == QValidator::Invalid, qPrintable(text));
    }
    QString empty;
    QVERIFY(validator.validate(empty, pos) == QValidator::Intermediate);
}
