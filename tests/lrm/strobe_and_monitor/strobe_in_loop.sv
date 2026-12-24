// Every call of a $strobe prints, and each prints the values at the end of the step.
module top;
  int m [0:3];
  int i;

  initial begin
    m[0] = 10;
    m[1] = 11;
    m[2] = 12;
    m[3] = 13;
    for (i = 0; i < 3; i = i + 1)
      $strobe("i=%0d m=%0d", i, m[i]);
    #10 $finish;
  end
endmodule
