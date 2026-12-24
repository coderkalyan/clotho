// 23.11: a bind in a module with two instances takes effect twice, so its instance names
// clash in the target.
module tgt;
  logic [7:0] v = 8'h11;
endmodule

module mon(input logic [7:0] d);
endmodule

module holder;
  bind tgt mon chk(v);
endmodule

module top;
  tgt a();
  holder h1();
  holder h2();
endmodule
