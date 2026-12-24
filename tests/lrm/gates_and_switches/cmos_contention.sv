// 28.9, 28.12.2: whichever half of a cmos conducts drives the net at full strength, so a 0 ties
// with another strong driver of 1.
module top;
  logic d, n, p;
  wire w;
  assign w = 1'b1;
  cmos s1 (w, d, n, p);
  initial begin
    d = 1'b0; n = 1'b0; p = 1'b1;
    #1 $display("data 0, both off %v", w);
    p = 1'b0;
    #1 $display("data 0, pmos on  %v", w);
    n = 1'b1; p = 1'b1;
    #1 $display("data 0, nmos on  %v", w);
    d = 1'b1; n = 1'b0; p = 1'b0;
    #1 $display("data 1, pmos on  %v", w);
  end
endmodule
