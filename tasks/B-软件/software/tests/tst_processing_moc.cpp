/****************************************************************************
** Meta object code from reading C++ file 'tst_processing.h'
**
** Created by: The Qt Meta Object Compiler version 68 (Qt 6.8.3)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include "tst_processing.h"
#include <QtCore/qmetatype.h>

#include <QtCore/qtmochelpers.h>

#include <memory>


#include <QtCore/qxptype_traits.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'tst_processing.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 68
#error "This file was generated using the moc from 6.8.3. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

#ifndef Q_CONSTINIT
#define Q_CONSTINIT
#endif

QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
QT_WARNING_DISABLE_GCC("-Wuseless-cast")
namespace {
struct qt_meta_tag_ZN14ProcessingTestE_t {};
} // unnamed namespace


#ifdef QT_MOC_HAS_STRINGDATA
static constexpr auto qt_meta_stringdata_ZN14ProcessingTestE = QtMocHelpers::stringData(
    "ProcessingTest",
    "initTestCase",
    "",
    "factoryHonorsFrozenConfigurationAndWindowSizes",
    "causalFiltersAndResultMetadataAreTraceable",
    "warmupRequiresAFullWindowBeforeAnyHeartRate",
    "representativeScenariosAndFiltersRejectUnreliableSignals",
    "configuredHeartRateBoundsAreNeverBypassed",
    "sineBoundaryHeartRatesStayWithinTolerance",
    "gapsTimestampDiscontinuitiesAndResetDiscardPartialHistory",
    "contactLossAndSaturationAreExplicitReasons",
    "sameContextAndRawWindowAreDeterministic",
    "changingFrozenContextChangesMetadataAndOutput"
);
#else  // !QT_MOC_HAS_STRINGDATA
#error "qtmochelpers.h not found or too old."
#endif // !QT_MOC_HAS_STRINGDATA

Q_CONSTINIT static const uint qt_meta_data_ZN14ProcessingTestE[] = {

 // content:
      12,       // revision
       0,       // classname
       0,    0, // classinfo
      11,   14, // methods
       0,    0, // properties
       0,    0, // enums/sets
       0,    0, // constructors
       0,       // flags
       0,       // signalCount

 // slots: name, argc, parameters, tag, flags, initial metatype offsets
       1,    0,   80,    2, 0x08,    1 /* Private */,
       3,    0,   81,    2, 0x08,    2 /* Private */,
       4,    0,   82,    2, 0x08,    3 /* Private */,
       5,    0,   83,    2, 0x08,    4 /* Private */,
       6,    0,   84,    2, 0x08,    5 /* Private */,
       7,    0,   85,    2, 0x08,    6 /* Private */,
       8,    0,   86,    2, 0x08,    7 /* Private */,
       9,    0,   87,    2, 0x08,    8 /* Private */,
      10,    0,   88,    2, 0x08,    9 /* Private */,
      11,    0,   89,    2, 0x08,   10 /* Private */,
      12,    0,   90,    2, 0x08,   11 /* Private */,

 // slots: parameters
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,

       0        // eod
};

Q_CONSTINIT const QMetaObject ProcessingTest::staticMetaObject = { {
    QMetaObject::SuperData::link<QObject::staticMetaObject>(),
    qt_meta_stringdata_ZN14ProcessingTestE.offsetsAndSizes,
    qt_meta_data_ZN14ProcessingTestE,
    qt_static_metacall,
    nullptr,
    qt_incomplete_metaTypeArray<qt_meta_tag_ZN14ProcessingTestE_t,
        // Q_OBJECT / Q_GADGET
        QtPrivate::TypeAndForceComplete<ProcessingTest, std::true_type>,
        // method 'initTestCase'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'factoryHonorsFrozenConfigurationAndWindowSizes'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'causalFiltersAndResultMetadataAreTraceable'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'warmupRequiresAFullWindowBeforeAnyHeartRate'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'representativeScenariosAndFiltersRejectUnreliableSignals'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'configuredHeartRateBoundsAreNeverBypassed'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'sineBoundaryHeartRatesStayWithinTolerance'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'gapsTimestampDiscontinuitiesAndResetDiscardPartialHistory'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'contactLossAndSaturationAreExplicitReasons'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'sameContextAndRawWindowAreDeterministic'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'changingFrozenContextChangesMetadataAndOutput'
        QtPrivate::TypeAndForceComplete<void, std::false_type>
    >,
    nullptr
} };

void ProcessingTest::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    auto *_t = static_cast<ProcessingTest *>(_o);
    if (_c == QMetaObject::InvokeMetaMethod) {
        switch (_id) {
        case 0: _t->initTestCase(); break;
        case 1: _t->factoryHonorsFrozenConfigurationAndWindowSizes(); break;
        case 2: _t->causalFiltersAndResultMetadataAreTraceable(); break;
        case 3: _t->warmupRequiresAFullWindowBeforeAnyHeartRate(); break;
        case 4: _t->representativeScenariosAndFiltersRejectUnreliableSignals(); break;
        case 5: _t->configuredHeartRateBoundsAreNeverBypassed(); break;
        case 6: _t->sineBoundaryHeartRatesStayWithinTolerance(); break;
        case 7: _t->gapsTimestampDiscontinuitiesAndResetDiscardPartialHistory(); break;
        case 8: _t->contactLossAndSaturationAreExplicitReasons(); break;
        case 9: _t->sameContextAndRawWindowAreDeterministic(); break;
        case 10: _t->changingFrozenContextChangesMetadataAndOutput(); break;
        default: ;
        }
    }
    (void)_a;
}

const QMetaObject *ProcessingTest::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *ProcessingTest::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_meta_stringdata_ZN14ProcessingTestE.stringdata0))
        return static_cast<void*>(this);
    return QObject::qt_metacast(_clname);
}

int ProcessingTest::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QObject::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 11)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 11;
    }
    if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 11)
            *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType();
        _id -= 11;
    }
    return _id;
}
QT_WARNING_POP
