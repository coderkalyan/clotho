// 8.24: the out-of-block declaration does not repeat the qualifiers.
class C; extern virtual function int f(); endclass virtual function int C::f(); return 1; endfunction
module t;
endmodule
