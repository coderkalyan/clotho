// A clocking block reached through a handle to an instance under another top-level module
// (14.13, 14.16, 25.9).
interface bus (
    input bit clk
);
  logic [7:0] d = 3;
  logic [7:0] q = 0;
  clocking cb @(posedge clk);
    input d;
    output q;
  endclocking
endinterface

package p;
  virtual bus v;
endpackage

module user #(
    parameter int T = 1
);
  initial begin
    #T @(p::v.cb) $display("%0d sample %0d", $time, p::v.cb.d);
    p::v.cb.q <= 8'(T);
  end
endmodule

module a_top;
  user #(1) u();
endmodule

module m_top;
  bit clk = 0;
  bus b(clk);
  initial begin
    p::v = b;
    #10 clk = 1;
    #5 $display("driven %0d", b.q);
    clk = 0;
    b.d = 4;
    #15 clk = 1;
    #5 $display("driven %0d", b.q);
  end
endmodule

module z_top;
  user #(21) u();
endmodule
