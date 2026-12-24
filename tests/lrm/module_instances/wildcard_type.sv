// 23.3.2.4: like .name, .* is an error if the signal of the same name does not have an
// equivalent type. The port does not take its default value instead.
module top;
  logic [7:0] a = 8'h11, b = 8'h22;
  logic [3:0] c = 4'h3;
  show u(.*);
endmodule

module show(input wire [7:0] a, input wire [7:0] b, input wire [7:0] c = 8'hCC);
endmodule
