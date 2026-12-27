// The static keyword is applied to both a constraint prototype and its external block, or to neither
// (18.5.10). Here only the external block is static, so the design is illegal.
module t;
  class C;
    rand bit [3:0] v;
    extern constraint k;
  endclass
  static constraint C::k { v == 2; }
  initial $display("unreached");
endmodule
