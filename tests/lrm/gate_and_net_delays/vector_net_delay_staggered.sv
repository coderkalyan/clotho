// 10.3.3, 6.6.7. Ruling, 10.3.3 only implies it: a net delay works bit by bit, so a change
// of one bit does not disturb another bit's change that is on its way.
module top;
  logic [1:0] a = 2'b00;
  wire [1:0] #5 w;
  assign w = a;
  always @(w) if ($time >= 100) $display("%0d w=%b", $time, w);
  initial begin
    #100 a[0] = 1;
    #3 a[1] = 1;
    #20 $finish;
  end
endmodule
