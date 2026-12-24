// 8.21: a non-abstract class shall have implementations of all pure virtual methods,
// also of those that its abstract base class left over from an earlier one.
module t;
  virtual class A;
    pure virtual function string f();
    pure virtual function string g();
  endclass

  virtual class B extends A;
    virtual function string f(); return "B.f"; endfunction
  endclass

  class C extends B; endclass
endmodule
