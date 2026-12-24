// 28.12.4, Figure 28-25: wired logic applies to every pair of strength levels. StL and Pu0
// make the 650 of the figure, and Pu1 is its other signal. With StH in place of StL, the wor
// has a known value where the rules of 28.12.3 could give x.
module top;
  wand a;
  wor o, h;
  assign (highz1, strong0) a = 1'bx;
  assign (pull1, pull0) a = 1'b0;
  assign (pull1, pull0) a = 1'b1;
  assign (highz1, strong0) o = 1'bx;
  assign (pull1, pull0) o = 1'b0;
  assign (pull1, pull0) o = 1'b1;
  assign (strong1, highz0) h = 1'bx;
  assign (pull1, pull0) h = 1'b1;
  assign (pull1, pull0) h = 1'b0;
  initial begin
    #1;
    $display("and L %v", a);
    $display("or L %v", o);
    $display("or H %v", h);
  end
endmodule
