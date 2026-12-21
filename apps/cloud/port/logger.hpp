#pragma once
namespace brls{struct Logger{
template<class... A> static void error(A&&...){}
template<class... A> static void debug(A&&...){}
template<class... A> static void info(A&&...){}
template<class... A> static void warning(A&&...){}
};}
