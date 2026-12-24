// 8.24: an extern method has only one out-of-block declaration.
class C;
  extern function int f();
endclass
function int C::f(); return 1; endfunction function int C::f(); return 1; endfunction
module t;
endmodule
