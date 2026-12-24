// 28.16: a single delay value is used for every transition, also to x and z.
module top;
  logic d = 0, en = 1;
  wire y;
  bufif1 #5 g(y, d, en);
  always @(y) if ($time >= 100) $display("%0d y=%b", $time, y);
  initial begin
    #100 d = 1;
    #20 d = 0;
    #20 d = 1'bx;
    #20 en = 0;
    #20 $finish;
  end
endmodule
