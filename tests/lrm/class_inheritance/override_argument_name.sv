// 8.20: the argument names of an override shall be identical to the prototype's.
module t;
  class Base;
    virtual function int by_name(int a); return 1; endfunction
  endclass

  class Derived extends Base;
    virtual function int by_name(int b); return 2; endfunction
  endclass
endmodule
