// 8.20: const ref and ref are different directions of an argument (13.3).
module t;
  class Base;
    virtual function int by_const(ref int a); return 1; endfunction
  endclass

  class Derived extends Base;
    virtual function int by_const(const ref int a); return 2; endfunction
  endclass
endmodule
