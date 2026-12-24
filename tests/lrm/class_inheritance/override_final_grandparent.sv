// 8.20: no further override of a final method is allowed in any later class, also not
// below one that only inherits it.
module t;
  class Base;
    virtual function string f2(); return "Base"; endfunction
  endclass

  class A extends Base;
    virtual function :extends :final string f2(); return "A"; endfunction
  endclass

  class B extends A;
  endclass

  class C extends B;
    virtual function string f2(); return "C"; endfunction
  endclass
endmodule
