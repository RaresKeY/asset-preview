#pragma once

class QJsonObject;
class QLocalSocket;

bool incomingAgentRequest(QLocalSocket* socket,const QJsonObject& request);
