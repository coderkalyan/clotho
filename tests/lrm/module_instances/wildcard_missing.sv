// 23.3.2.4: for a port without a default value, .* is an error like .name if no signal
// has the name of the port.
module top;
  logic [7:0] a = 8'h11, b = 8'h22;
  show u(.*);
endmodule

module show(input wire [7:0] a, b, c);
endmodule
