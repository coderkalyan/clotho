// An event control on a clocking block input uses the sampled values.
interface bus (input logic clk);
  logic d = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
endinterface

module top;
  logic clk = 0;
  bus b(clk);
  virtual bus v = b;

  initial repeat (3) begin
    #10 clk = 1;
    #10 clk = 0;
  end

  initial #12 b.d = 1;

  initial @(posedge v.cb.d) $display("%0d", $time);
endmodule
