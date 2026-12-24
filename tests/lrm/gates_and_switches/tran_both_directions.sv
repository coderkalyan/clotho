// 28.8: tran conducts in either direction and holds nothing once both sides are undriven.
module top;
  logic da, ea, db, eb;
  wire a, b;
  bufif1 g1 (a, da, ea);
  bufif1 g2 (b, db, eb);
  tran t1 (a, b);
  initial begin
    da = 1'b1; ea = 1'b1; db = 1'b0; eb = 1'b0;
    #1 $display("a drives: %v %v", a, b);
    ea = 1'b0; eb = 1'b1;
    #1 $display("b drives: %v %v", a, b);
    eb = 1'b0;
    #1 $display("none:     %v %v", a, b);
  end
endmodule
