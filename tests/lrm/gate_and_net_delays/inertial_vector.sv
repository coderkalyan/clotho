// 10.3.3 b, d: the values compared and rescheduled are those of the whole right-hand
// side, so a bit whose scheduled value stays the same waits again with the others.
module top;
  logic [3:0] a = 4'b0000;
  wire [3:0] v;
  assign #10 v = a;
  always @(v) if ($time >= 100) $display("%0d v=%b", $time, v);
  initial begin
    #100 a = 4'b0001;
    #5 a = 4'b0011;
    #30 $finish;
  end
endmodule
