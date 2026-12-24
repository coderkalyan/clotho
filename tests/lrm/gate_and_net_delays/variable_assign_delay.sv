// 10.3: a continuous assignment to a variable takes one delay, for every change.
module top;
  logic a = 0;
  logic v;
  assign #5 v = a;
  always @(v) if ($time >= 100) $display("%0d v=%b", $time, v);
  initial begin
    #100 a = 1;
    #20 a = 0;
    #20 a = 1'bz;
    #20 a = 1'bx;
    #20 $finish;
  end
endmodule
