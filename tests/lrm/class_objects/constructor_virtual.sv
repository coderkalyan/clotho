// 8.7: a constructor shall not be virtual.
class C;
  int x;
  virtual function new(); endfunction
endclass

module top;
  C c;
endmodule
