module top;
  real r;
  int n;
  initial begin
    r = 1.0;
    n = $countbits(r, '1);
    $display("done");
  end
endmodule
