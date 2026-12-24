// 8.20: a method specified extends shall override a virtual method; the one of the
// same name in the base class is not virtual.
module t;
  class Base;
    function string f1(); return "Base"; endfunction
  endclass

  class A extends Base;
    virtual function :extends string f1(); return "A"; endfunction
  endclass
endmodule
