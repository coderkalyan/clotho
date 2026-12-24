// 23.3.2.4: .* uses the default value of a port only if no signal has its name.
module top;
  logic [7:0] present = 8'h11;
  show u(.*);
  initial #1 $display("present=%h absent=%h", u.present, u.absent);
endmodule

module show(input logic [7:0] present = 8'hAA, input logic [7:0] absent = 8'hBB);
endmodule
