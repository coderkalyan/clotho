// 8.20: an argument with a default in the prototype shall have one in the override.
module t;
  class Base;
    virtual function int with_default(int a = 1); return 1; endfunction
  endclass

  class Derived extends Base;
    virtual function int with_default(int a); return 2; endfunction
  endclass
endmodule
