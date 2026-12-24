// A.8.5, 10.6.2 (ruling): a target concatenation holds only nets or only variables.
module top;
  wire n;
  logic v;
  initial begin
    force {n, v} = 2'b11;
  end
endmodule
