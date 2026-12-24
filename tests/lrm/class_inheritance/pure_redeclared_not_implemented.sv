// 8.21: a pure virtual method that overrides an implementation shall be implemented
// anew; the implementation above it does not count.
module t;
  class A;
    virtual function string f(); return "A"; endfunction
  endclass

  virtual class B extends A;
    pure virtual function string f();
  endclass

  class C extends B; endclass
endmodule
