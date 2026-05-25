// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __ERRORCODE_H__
#define __ERRORCODE_H__


namespace dandelion {

enum class ErrorCode : uint32_t {
    Success = 0,
    Failed = 1,
    RateLimited = 1000,
};

} // namespace dandelion
#endif // __ERRORCODE_H__