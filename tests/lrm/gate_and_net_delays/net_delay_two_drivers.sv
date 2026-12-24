// 28.16, 6.6.1: a net delay postpones the value resolved from all drivers of the net, when
// they come to conflict and when they come to agree.
module top;
  logic a = 0, b = 0;
  wire #4 w;
  assign w = a;
  assign w = b;
  always @(w) if ($time >= 100) $display("%0d w=%b", $time, w);
  initial begin
    #100 a = 1;       // conflict
    #20 b = 1;        // agree at 1
    #20 a = 0;        // conflict
    #20 b = 0;        // agree at 0
    #20 $finish;
  end
endmodule
