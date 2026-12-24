// 23.11: the actual ports of a bind can be any expression over the target's names: its
// functions, its instances and full hierarchical names.
module top;
  logic [7:0] v4 = 8'h77;
  tgt a();
  bind tgt mon chk(.p1(f({v1, 1'b0, b1.c}, v2 & v3)), .p2(top.v4));
  initial #1 $display("p1=%h p2=%h", a.chk.p1, a.chk.p2);
endmodule

module tgt;
  logic v1 = 1'b1;
  logic [2:0] v2 = 3'b110, v3 = 3'b011;
  leaf b1();
  function logic [7:0] f(input logic [2:0] x, input logic [2:0] y);
    return {2'b00, x, y};
  endfunction
endmodule

module leaf;
  logic c = 1'b1;
endmodule

module mon(input logic [7:0] p1, input logic [7:0] p2);
endmodule
