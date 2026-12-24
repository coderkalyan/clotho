// 23.3.2.3: .name needs equivalent types. A signed and an unsigned type of the same width
// are not equivalent (6.22.2).
module top;
  logic signed [7:0] d = 8'hA1;
  show u(.d);
endmodule

module show(input logic [7:0] d);
endmodule
