// 8.24: a repeated default must be syntactically identical, not just equal in value.
class C; extern function int f(int a = 2); endclass function int C::f(int a = 1 + 1); return a; endfunction
module t;
endmodule
