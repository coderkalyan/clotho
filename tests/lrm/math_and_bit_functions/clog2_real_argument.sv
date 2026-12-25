module top;
  real r;
  int n;
  initial begin
    r = 8.0;
    n = $clog2(r);
    $display("done");
  end
endmodule
