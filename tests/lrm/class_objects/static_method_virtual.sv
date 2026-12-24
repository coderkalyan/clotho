// 8.10: a static method cannot be virtual.
class C;
  int x;
  static virtual function void f(); endfunction
endclass

module top;
  C c;
endmodule
