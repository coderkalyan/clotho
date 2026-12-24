// 8.24: the return type must match the prototype.
class C; extern function int f(); endclass function shortint C::f(); return 1; endfunction
module t;
endmodule
