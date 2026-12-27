// A pure constraint cannot be final.
module t;
  virtual class A;
    rand bit [3:0] x;
    pure constraint :final c;
  endclass

  initial $display("done");
endmodule
