// 8.24: a name must resolve to one declaration in the prototype and the header.
typedef int T;
class C; extern function void f(T x); typedef real T; endclass function void C::f(T x); endfunction
module t;
endmodule
