// 23.4, 6.10: a port connection in a nested module reaches a net of the module around it
// and declares no implicit net of that name.
module top;
  wire w;
  module inner;
    one g(w);
  endmodule
  inner i();
  initial #1 $display("w=%b", w);
endmodule

module one(output wire o);
  assign o = 1'b1;
endmodule
