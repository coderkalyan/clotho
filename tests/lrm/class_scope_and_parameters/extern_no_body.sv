// 8.24: an extern method needs an out-of-block declaration, even if it is never called.
class C;
  extern function int f();
endclass

module t;
endmodule
