// 8.20: a return type that is no class shall match; int and integer do not.
module t;
  class Base;
    virtual function int by_name(int a); return 1; endfunction
  endclass

  class Derived extends Base;
    virtual function integer by_name(int a); return 2; endfunction
  endclass
endmodule
