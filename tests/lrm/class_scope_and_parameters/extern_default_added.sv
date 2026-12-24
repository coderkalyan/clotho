// 8.24: the out-of-block declaration cannot add a default the prototype lacks.
class C; extern function int f(int a); endclass function int C::f(int a = 2); return a; endfunction
module t;
endmodule
