// 8.21, 8.15: super does not reach past a pure virtual method to the implementation
// that it overrides.
module t;
  class A;
    virtual function string f(); return "A"; endfunction
  endclass

  virtual class B extends A;
    pure virtual function string f();
  endclass

  class C extends B;
    virtual function string f(); return super.f(); endfunction
  endclass
endmodule
