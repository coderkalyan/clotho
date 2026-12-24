// 8.20: the argument directions of an override shall be identical to the prototype's.
module t;
  class Base;
    virtual function void by_direction(output int a); a = 1; endfunction
  endclass

  class Derived extends Base;
    virtual function void by_direction(inout int a); a = 2; endfunction
  endclass
endmodule
