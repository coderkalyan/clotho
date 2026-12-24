// 8.21, 8.15: super selects the base's own version of a method, and a pure virtual
// method has no implementation to call.
module t;
  virtual class A;
    pure virtual function string f();
  endclass

  class B extends A;
    virtual function string f(); return super.f(); endfunction
  endclass
endmodule
