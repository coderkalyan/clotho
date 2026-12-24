module top;
  real s;
  int r;
  initial begin
    s = 1.0;
    r = $random(s);
    $display("done");
  end
endmodule
