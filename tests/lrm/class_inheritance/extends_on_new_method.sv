// 8.20: a method specified extends shall override a virtual method; no base class has
// one of this name.
module t;
  class Base;
    function string f1(); return "Base"; endfunction
  endclass

  class A extends Base;
    virtual function :extends string f5(); return "A"; endfunction
  endclass
endmodule
