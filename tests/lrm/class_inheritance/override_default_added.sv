// 8.20: an argument without a default in the prototype shall have none in the
// override.
module t;
  class Base;
    virtual function int without_default(int a); return 1; endfunction
  endclass

  class Derived extends Base;
    virtual function int without_default(int a = 1); return 2; endfunction
  endclass
endmodule
