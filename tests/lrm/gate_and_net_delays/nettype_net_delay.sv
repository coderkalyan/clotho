// 6.7, 10.3.3: a net of a user-defined nettype can be declared with one net delay.
module top;
  nettype logic [3:0] nib;
  logic [3:0] a = 4'b1111;
  nib #4 n;
  nib #4 unused;
  assign n = a;
  always @(n) if ($time >= 100) $display("%0d n=%b", $time, n);
  initial begin
    #100 a = 4'b0000;
    #20 a = 4'b1010;
    #20 $finish;
  end
endmodule
