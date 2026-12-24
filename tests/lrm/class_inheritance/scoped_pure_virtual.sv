// 8.21, 8.23: a call that names the base class selects its version as super does, and
// a pure virtual method has no implementation to call.
module t;
  virtual class A;
    pure virtual function string f();
  endclass

  class B extends A;
    virtual function string f(); return A::f(); endfunction
  endclass
endmodule
