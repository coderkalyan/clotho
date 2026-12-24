// 23.11: more than one bind can insert into the same target.
module tgt;
  logic [7:0] v = 8'h11, w = 8'h22;
endmodule

module mon(input logic [7:0] d);
endmodule

module top;
  tgt a();
  bind tgt mon chk1(v); bind tgt mon chk2(w);
  initial #1 $display("chk1: %h, chk2: %h", a.chk1.d, a.chk2.d);
endmodule
