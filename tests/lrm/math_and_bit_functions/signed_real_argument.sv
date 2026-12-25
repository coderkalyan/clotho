module top;
  real r;
  int n;
  initial begin
    r = 1.5;
    n = $signed(r);
    $display("done");
  end
endmodule
