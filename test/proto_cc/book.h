// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __BOOK_H__
#define __BOOK_H__


#include <memory>
#include <iostream>
#include <string.h>
#include <sstream>
#include "dispatcher_cc/serialize.h"


namespace dandelion {

struct BookReq : public cc::RpcMessage {
    enum Uri {
        URI = (200 << 8 | 101)
    };

    std::string name;
    uint32_t age;
    std::vector<std::string> book;
    std::list<std::map<std::string, std::string> > detail;
    std::map<std::string, std::string> extend;

    virtual void serialize(cc::Payload& p) const override {
        p << name << age << book << detail << extend;
    }

    virtual void unserialize(const cc::Payload& p) override {
        p >> name >> age >> book >> detail >> extend;
    }

    virtual std::shared_ptr<RpcMessage> clone() const override {
        return std::make_shared<BookReq>(*this);
    }

    template<typename T>
    std::string dumpVector(const std::vector<T>& v) const {
        std::stringstream ss;
        for (auto & i : v) {
            ss << "(" << i << ")";
        }
        return ss.str();
    }    

    std::string dumpDetail() const {
        std::stringstream ss;
        for (auto & i : detail) {
            for (auto & t : i) {
                ss << "(" << t.first << "," << t.second << ")";
            }
        }
        return ss.str();
    }

    std::string dumpExtend() const {
        std::stringstream ss;
        for (auto & i : extend) {
            ss << "(" << i.first << "," << i.second << ")";
        }
        return ss.str();
    }

    std::string dump() const {
        std::stringstream ss;
        ss << "[name:" << name
            << ",age:" << age
            << ",book:" << dumpVector(book)
            << ",detail:" << dumpDetail()
            << ",extend:" << dumpExtend()
            << "]";
        return ss.str();
    }
};

struct BookRsp : public cc::RpcMessage {
    enum Uri {
        URI = (200 << 8 | 102)
    };

    std::map<std::string, std::string> extend;

    virtual void serialize(cc::Payload& p) const override {
        p << error_code << error_msg << extend;
    }

    virtual void unserialize(const cc::Payload& p) override {
        p >> error_code >> error_msg >> extend;
    }

    virtual std::shared_ptr<RpcMessage> clone() const override {
        return std::make_shared<BookRsp>(*this);
    }

    virtual void setErrorCode(uint32_t error_code) override {
        this->error_code = error_code;
    }
    virtual void setErrorMsg(const std::string& error_msg) override {
        this->error_msg = error_msg;
    }

    uint32_t getErrorCode() const {
        return error_code;
    }

    std::string getErrorMsg() const {
        return error_msg;
    }

    std::string dumpExend() const {
        std::stringstream ss;
        for (auto & i : extend) {
            ss << "(" << i.first << "," << i.second << ")";
        }
        return ss.str();
    }

    std::string dump() const {
        std::stringstream ss;
        ss << "[error_code:" << error_code
            << ",error_msg:" << error_msg
            << ",extend:" << dumpExend()
            << "]";
        return ss.str();
    }
};

} // namespace dandelion

#endif // __BOOK_H__