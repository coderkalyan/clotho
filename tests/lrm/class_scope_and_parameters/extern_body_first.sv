// 8.24: an out-of-block declaration follows the class declaration.
function int C::f(); return 1; endfunction class C; extern function int f(); endclass
module t;
endmodule
