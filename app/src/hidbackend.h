#pragma once
#include <QByteArray>
#include <QString>
#include <QVector>
#include <memory>

struct HidCandidate { QByteArray path; QString serial; };
class HidBackend {
public:
    virtual ~HidBackend() = default;
    virtual QVector<HidCandidate> enumerate() = 0;
    virtual bool open(const QByteArray &path) = 0;
    virtual void close() = 0;
    virtual int write(const QByteArray &report) = 0;
    virtual int read(QByteArray &report) = 0; // 0 = idle, -1 = removed/error
    virtual QString error() const = 0;
};
std::unique_ptr<HidBackend> makeHidBackend();
