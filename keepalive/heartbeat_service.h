#include <memory>
#include <cstdlib>
#include "heartbeat.pb.h"


using namespace google::protobuf;
using namespace dandelion;


class HeartbeatService {
public:
    using HeartbeatReqPtr = std::shared_ptr<HeartbeatReq>;
    using HeartbeatRspPtr = std::shared_ptr<HeartbeatRsp>;

    static HeartbeatService& getInstance() {
    	static HeartbeatService instance;
    	return instance;
    }

    void onHeartbeatReq(const HeartbeatReqPtr& req, 
                        const HeartbeatRspPtr& rsp) {
        rsp->set_error_code(0);
        rsp->set_timestamp(time(nullptr));
        rsp->set_type(HeartbeatType::Pong);
    }

private:
	HeartbeatService() {}
};