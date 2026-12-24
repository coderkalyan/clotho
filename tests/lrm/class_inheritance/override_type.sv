// 8.20, 6.22.1 e: the argument types shall match; these two are only equivalent.
module t;
  class Base;
    virtual function int by_type(byte a); return 1; endfunction
  endclass

  class Derived extends Base;
    virtual function int by_type(bit signed [0:7] a); return 2; endfunction
  endclass
endmodule
