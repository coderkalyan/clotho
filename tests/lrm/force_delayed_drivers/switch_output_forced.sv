// Switches with and without a delay drive variables. Turning a switch off
// during the force does not put z on the variable; the release does, and the
// switch then drives 1 and z again.
module top;
  logic d, g, yd, yn;
  nmos #5 sd(yd, d, g);
  nmos    sn(yn, d, g);
  initial begin
    d = 1;
    g = 1;
    #10 force yd = 0;
    force yn = 0;
    #2  g = 0;
    #10 $display("forced yd=%b yn=%b", yd, yn);
    release yd;
    release yn;
    #1  $display("restored yd=%b yn=%b", yd, yn);
    #9  g = 1;
    #10 $display("on yd=%b yn=%b", yd, yn);
    g = 0;
    #10 $display("off yd=%b yn=%b", yd, yn);
    $finish;
  end
endmodule
