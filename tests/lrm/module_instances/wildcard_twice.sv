// 23.3.2.4: .* may appear at most once in a port list.
module top;
  logic [7:0] a = 8'h11, b = 8'h22, c = 8'h33, x = 8'h99;
  show u(.*, .b(x), .*);
endmodule

module show(input wire [7:0] a, b, c);
endmodule
