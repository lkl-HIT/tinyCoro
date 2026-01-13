#pragma once

#include <string>
#include <string_view>

class Person {
public:
    std::string name;
    int         age;

    // 适配 simple_pack 的序列化接口
    template <typename Serializer>
    void serialize(Serializer& s) const {
        s.serialize(name);
        s.serialize(age);
    }
    
    // 适配 simple_pack 的反序列化接口
    template <typename Deserializer>
    void deserialize(Deserializer& d) {
        d.deserialize(name);
        d.deserialize(age);
    }
};
