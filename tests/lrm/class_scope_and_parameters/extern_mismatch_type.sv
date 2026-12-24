// 8.24: the argument types must match the prototype.
class C; extern function int f(int a); endclass function int C::f(shortint a); return a; endfunction
module t;
endmodule
