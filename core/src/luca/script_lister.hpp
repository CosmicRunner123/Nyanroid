#pragma once

// Takes operands one after another and writes down what they are: for decodeOperands() in script_ops.cpp and script_ops_litbus.cpp.

#include "nyan/luca/script_ops.hpp"

namespace nyan::luca {

class Lister {
public:
    Lister(ByteSpan operands, const ScriptDialect& dialect, DecodedOperands& out) : r(operands, dialect), out_(out) {}

    int32_t i16(const char* name, int32_t missing = 0) { return add(OperandType::Int16, name, r.i16(missing)); }
    int32_t u16(const char* name) { return add(OperandType::UInt16, name, r.u16()); }
    int32_t s8(const char* name, int32_t missing = 0) { return add(OperandType::Int8, name, r.s8(missing)); }
    int32_t u8(const char* name) { return add(OperandType::UInt8, name, r.u8()); }
    int32_t i32(const char* name, int32_t missing = 0) { return add(OperandType::Int32, name, r.i32(missing)); }
    void i64(const char* name) {
        const int64_t v = r.i64();
        add(OperandType::Int64, name, static_cast<int32_t>(v));
        out_.list.back().wide = v;
    }
    int32_t label(const char* name, int32_t missing = 0) { return add(OperandType::Label, name, r.label(missing)); }
    int32_t task(const char* name) { return add(OperandType::Task, name, r.i16()); }
    void f32(const char* name, float missing = 0.0f) { addFloat(OperandType::Float, name, r.f32(missing)); }
    void f32OrMissing(const char* name, float missing = 0.0f) { addFloat(OperandType::FloatOrMissing, name, r.f32OrMissing(missing)); }
    // LITBUS_WIN32.exe 0x491910: -32768 stands for "not given", too.
    int32_t place(const char* name) {
        const int32_t v = r.i16(-32768);
        const int32_t out = add(OperandType::Int16, name, v);
        if (v == -32768) out_.list.back().present = false;
        return out;
    }
    // Another default for the last operand.
    void setLast(int32_t value) { out_.list.back().value = value; }
    void unknown() { out_.known = false; }
    void half(const char* name, float missing = 0.0f) { addFloat(OperandType::Half, name, r.half(missing)); }
    void text(const char* name) { addText(OperandType::Text, name, r.text()); }
    void textToExpand(const char* name) { addText(OperandType::TextToExpand, name, r.textToExpand()); }
    void utf16Text(const char* name) { addText(OperandType::Utf16Text, name, r.utf16Text()); }
    void utf8Text(const char* name) { addText(OperandType::Utf8Text, name, r.utf8Text()); }
    void expression(const char* name, int32_t missing = 0) {
        const ScriptExpression e = r.expression();
        add(OperandType::Expression, name, e.kind == ScriptExpression::Kind::Number ? e.number : missing);
        out_.list.back().text = e.text;
    }
    void marks(const char* name) {
        const MessageMarks m = r.messageMarks();
        add(OperandType::Marks, name, (m.undo ? 1 : 0) | (m.wait ? 2 : 0) | (m.cont ? 4 : 0) | (m.finish ? 8 : 0) | (m.log ? 16 : 0));
    }
    void rest(const char* name) {
        const ByteSpan bytes = r.rest();
        add(OperandType::Rest, name, 0);
        out_.list.back().rest = bytes;
    }

    // The last operand's default is something the engine has at the moment the command runs.
    void orNow() {
        if (!out_.list.back().present) out_.list.back().dependsOnState = true;
    }
    bool atEnd() const { return r.atEnd(); }

    // The variable a command works on: its number, or minus a base that an expression's value is added to.
    void variable() {
        if (i16("variable") < 0) expression("variable index");
    }
    // The picture a command works on: group and index (a negative group: one of 32 layers).
    void picture() {
        s8("group");
        s8("index");
    }

    OperandReader r;

private:
    int32_t add(OperandType type, const char* name, int32_t value) {
        Operand o;
        o.type = type;
        o.name = name;
        o.present = r.present();
        o.offset = static_cast<uint32_t>(r.lastOffset());
        o.value = value;
        out_.list.push_back(o);
        return value;
    }
    void addFloat(OperandType type, const char* name, float value) {
        add(type, name, 0);
        out_.list.back().number = value;
    }
    void addText(OperandType type, const char* name, ScriptText value) {
        add(type, name, 0);
        out_.list.back().text = value;
    }

    DecodedOperands& out_;
};

// LITBUS_WIN32.exe's commands (script_ops_litbus.cpp).
void listEarlyOperands(Lister& l, Op op, const ScriptInstruction& in);

}  // namespace nyan::luca
