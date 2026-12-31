#pragma once
namespace prompts {
enum class Style { authored,xbox,dualsense,dualshock4,sense };
// Match the four public aliases in the locally generated movie.
constexpr char suffix(Style style){
    switch(style){
    case Style::xbox:return 'X';
    case Style::dualshock4:return '4';
    case Style::dualsense:return '5';
    case Style::sense:return 'S';
    default:return 'e';
    }
}
}
