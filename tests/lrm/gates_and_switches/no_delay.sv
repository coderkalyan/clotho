// 28.3.3: without a delay specification an output changes in the time step of its input.
module top;
  logic d = 1'b0, en = 1'b1;
  wire o1, o2, o3, o4, o5;
  buf     g1 (o1, d);
  bufif1  g2 (o2, d, en);
  nmos    g3 (o3, d, en);
  cmos    g4 (o4, d, en, 1'b1);
  tranif1 g5 (o1, o5, en);
  initial begin
    #5 d = 1'b1;
    $strobe("d=1:  %b %b %b %b %b", o1, o2, o3, o4, o5);
    #5 en = 1'b0;
    $strobe("en=0: %b %b %b %b %b", o1, o2, o3, o4, o5);
  end
endmodule
