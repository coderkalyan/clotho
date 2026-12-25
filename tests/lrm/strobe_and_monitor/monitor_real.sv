// A real argument changes when only its fraction does.
module top;
  real r;

  initial begin
    $monitor("r=%0.3f", r);
    r = 1.25;
    #10 r = 1.375;
    #10 $finish;
  end
endmodule
