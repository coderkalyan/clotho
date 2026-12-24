// 8.24: an out-of-block declaration is in the same scope as the class declaration.
class C; extern function int f(); endclass module t; function int C::f(); return 1; endfunction endmodule
