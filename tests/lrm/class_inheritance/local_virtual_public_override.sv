// 8.20: a local virtual method is a prototype too, and local is one of the qualifiers
// that an override shall repeat.
module t;
  class A;
    local virtual function string f(); return "A"; endfunction
  endclass

  class B extends A;
    virtual function string f(); return "B"; endfunction
  endclass
endmodule
