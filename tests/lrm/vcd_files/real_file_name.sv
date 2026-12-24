// The file name of $dumpfile is a string or an integral value, not a real.
module t;
  logic a = 0;
  real r = 1.5;
  initial begin
    $dumpfile(r);
    $dumpvars(0, a);
    #5 a = 1;
  end
endmodule
