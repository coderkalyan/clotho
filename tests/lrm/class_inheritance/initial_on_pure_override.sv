// 8.20: implementing a pure virtual method is overriding it, which initial forbids.
module t;
  virtual class Base;
    pure virtual function string f3();
  endclass

  virtual class A extends Base;
    virtual function :initial string f3(); return "A"; endfunction
  endclass
endmodule
