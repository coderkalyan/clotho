// A pure constraint and its overriding constraint match in the static keyword (18.5.10). Here the
// pure constraint is not static and its override is, so the design is illegal.
module t;
  virtual class P;
    rand bit [3:0] v;
    pure constraint k;
  endclass

  class Q extends P;
    static constraint k { v == 7; }
  endclass
  initial $display("unreached");
endmodule
