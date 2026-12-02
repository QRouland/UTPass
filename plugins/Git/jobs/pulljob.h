#ifndef PULLJOB_H
#define PULLJOB_H

#include "gitjob.h"

class PullJob : public GitJob
{
    Q_OBJECT
public:
    PullJob(QString path, cred_type cred);
signals:
    void resultReady(int code, QString message);
private:
    void run() override;
    QString m_path;
};

#endif