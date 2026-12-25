// 23.3.3.3: an array of nets can be connected to an inout port, where a pattern cannot (10.8).
module child (inout wire [7:0] p [2]);
  initial #1 $display("%0d %0d", p[0], p[1]);
endmodule

module top;
  wire [7:0] w [2];
  assign w = '{8'd3, 8'd4};
  child c (.p(w));
endmodule
