// 28.16: a net delay is selected by the change of the net's value, resolved by the rule of
// its own net type, not by the change of the driver that caused it.
module top;
  logic a = 1, b = 1'bz, p = 1, q = 1;
  wire #(2, 9) w;
  wand #(2, 9) v;
  assign w = a;
  assign w = b;
  assign v = p;
  assign v = q;
  always @(w) if ($time >= 100) $display("%0d wire=%b", $time, w);
  always @(v) if ($time >= 100) $display("%0d wand=%b", $time, v);
  initial begin
    #100 b = 0;       // driver z to 0, net 1 to x
    #20 a = 1'bz;     // driver 1 to z, net x to 0
    #20 q = 0;        // drivers 1 and 0: a wand goes to 0, not to x
    #20 $finish;
  end
endmodule
