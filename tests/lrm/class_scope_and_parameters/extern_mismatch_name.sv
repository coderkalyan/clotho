// 8.24: the argument names must match the prototype.
class C; extern function int f(int a); endclass function int C::f(int b); return b; endfunction
module t;
endmodule
