// 23.3.2.3: .name is an error if no signal has the name. It creates no implicit net and
// does not fall back on the default value of the port.
module top;
  logic [7:0] a = 8'h11, x = 8'h22;
  show u(.a, .b(x), .rst);
endmodule

module show(input logic [7:0] a, input logic [7:0] b, input logic rst = 1'b0);
endmodule
