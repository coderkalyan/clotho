module top;
  typedef logic signed [3:0] snib_t;
  snib_t [1:0] n;
  int w;
  initial begin
    n = 8'h8F;
    w = n[1];
    $display("element 1: %0d %b", w, n[1] < 0);
    w = n[0];
    $display("element 0: %0d", w);
    w = n;
    $display("whole: %0d %b", w, n < 0);
  end
endmodule
