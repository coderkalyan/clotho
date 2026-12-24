// 23.11: a bind shall not insert an instance below an instance made by another bind.
module tgt;
  logic [7:0] v = 8'h11;
endmodule

module mon(input logic [7:0] d);
endmodule

module aux(input logic [7:0] e);
endmodule

module top;
  tgt a();
endmodule

bind top.a mon chk(v);
bind top.a.chk aux x(d);
