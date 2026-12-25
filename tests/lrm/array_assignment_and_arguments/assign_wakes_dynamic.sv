module top;
  int d [] = '{1};
  int q [$];
  always @(d[0]) $display("time %0d: %0d", $time, d[0]);
  initial begin
    q = '{5, 6};
    #1 d = q;
    #1 d = {8, q};
    #1 $finish;
  end
endmodule
