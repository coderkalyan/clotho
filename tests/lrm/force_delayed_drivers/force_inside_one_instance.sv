// The force statement is in the module body, and only one of two instances
// executes it. The other instance is still driven.
module dly(input logic sel, input logic [7:0] a);
  logic [7:0] v;
  assign #5 v = a;
  initial begin
    #10 if (sel) force v = 8'hff;
    #20 if (sel) release v;
  end
endmodule

module top;
  logic [7:0] a;
  dly u1(1'b1, a);
  dly u2(1'b0, a);
  initial begin
    a = 8'h11;
    #15 a = 8'h22;
    #10 $display("forced u1=%h u2=%h", u1.v, u2.v);
    #15 $display("released u1=%h u2=%h", u1.v, u2.v);
    $finish;
  end
endmodule
