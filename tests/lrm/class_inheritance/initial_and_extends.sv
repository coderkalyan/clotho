// 8.20: initial and extends are mutually exclusive.
module t;
  class Base;
    virtual function string f3(); return "Base"; endfunction
  endclass

  class A extends Base;
    function :initial :extends string f3(); return "A"; endfunction
  endclass
endmodule
