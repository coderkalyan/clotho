// 8.24: the argument directions must match the prototype.
class C; extern function void f(output int a); endclass function void C::f(inout int a); a = 1; endfunction
module t;
endmodule
