// 23.3.2.3: .name connects the port to the signal of that name, not to the default
// value of the port, and mixes with explicit named connections.
module top;
  logic [7:0] a = 8'h11, x = 8'h22;
  logic rst = 1'b1;
  show u(.a, .b(x), .rst);
  initial #1 $display("a=%h b=%h rst=%b", u.a, u.b, u.rst);
endmodule

module show(input logic [7:0] a, input logic [7:0] b, input logic rst = 1'b0);
endmodule
