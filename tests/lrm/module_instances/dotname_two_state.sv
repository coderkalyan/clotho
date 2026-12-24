// 23.3.2.3: .name needs equivalent types. A 2-state and a 4-state type of the same width
// are not equivalent (6.22.2).
module top;
  bit [7:0] d = 8'hA1;
  show u(.d);
endmodule

module show(input logic [7:0] d);
endmodule
