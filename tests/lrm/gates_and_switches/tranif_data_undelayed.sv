// 28.8: the delay is for the control; the bidirectional terminals have no propagation delay.
module top;
  logic d = 1'b0;
  logic c = 1'b1;
  wire a, b;
  assign a = d;
  tranif1 #5 t1 (a, b, c);
  initial begin
    #20 d = 1'b1;
    $strobe("%b %b", a, b);
  end
endmodule
