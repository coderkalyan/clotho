// 28.8, 28.13: signals from both sides combine by strength on both nets. A supply crosses as
// strong, so it ties with a strong driver on the far side and still wins on its own.
module top;
  wire a, b, c, d, e, f;
  assign (strong1, strong0) a = 1'b1;
  assign (strong1, strong0) b = 1'b0;
  tran t1 (a, b);
  assign (strong1, strong0) c = 1'b1;
  assign (pull1, pull0) d = 1'b0;
  tran t2 (c, d);
  assign (supply1, supply0) e = 1'b0;
  assign (strong1, strong0) f = 1'b1;
  tran t3 (e, f);
  initial begin
    #1;
    $display("equal:   %v %v", a, b);
    $display("unequal: %v %v", c, d);
    $display("supply:  %v %v", e, f);
  end
endmodule
