// A call of $sformatf with constant arguments is a constant expression: it can set a
// parameter and, through it, choose a generate block.
module sformatf_constant;
  parameter int W = 8;
  localparam string NAME = $sformatf("w%0d_%s", W, "x");

  if (NAME == "w8_x") begin : g
    initial #1 $display("generated");
  end

  initial $display("%s", NAME);
endmodule
