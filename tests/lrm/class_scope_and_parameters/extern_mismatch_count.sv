// 8.24: the number of arguments must match the prototype.
class C; extern function int f(int a); endclass function int C::f(int a, int b); return a + b; endfunction
module t;
endmodule
