// A string variable is forced and then returns to the string that the delayed
// assignment delivered during the force.
module top;
  string t, s;
  assign #5 s = t;
  initial begin
    t = "one";
    #10 force s = "forced";
    #10 t = "two";
    #10 $display("forced s=%s", s);
    release s;
    #1  $display("released s=%s", s);
    $finish;
  end
endmodule
