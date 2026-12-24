// 8.20: a pure virtual method shall not be final.
module t;
  virtual class A;
    pure virtual function :final string f();
  endclass
endmodule
