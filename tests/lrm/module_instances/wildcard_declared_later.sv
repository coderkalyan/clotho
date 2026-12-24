// 23.3.2.4: .* for a signal declared after the instance is an error, even with a default.
module top;
  logic [7:0] a = 8'h11, b = 8'h22;
  show u(.*);
  logic [7:0] c = 8'h33;
endmodule

module show(input wire [7:0] a, input wire [7:0] b, input wire [7:0] c = 8'hCC);
endmodule
