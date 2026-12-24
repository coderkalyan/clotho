// The compared expression has its own width: 255 + 1 is 0 in 8 bits (7.12.1, 11.6.1).
module top;
  bit [7:0] q[$] = '{8'd5, 8'd255, 8'd9};
  bit [7:0] r[$];
  initial begin
    r = q.min(x) with (x + 8'd1);
    $display("min %0d", r[0]);
  end
endmodule
