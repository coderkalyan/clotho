// 10.6.2, 28.16: a force and a release act at once on a net with a net delay.
// Ruling, 10.6.2 does not mention a net delay: a release moves only the released bits; a
// change on its way to another bit still takes its delay.
module top;
  logic b = 0;
  logic [1:0] c = 2'b00;
  wire #0 n;
  wire [1:0] #5 v;
  assign n = b;
  assign v = c;
  initial begin
    #160 force n = 1'bz;
    #1 $display("%0d forced: n=%b", $time, n);
    #9 b = 1;
    release n;
    #1 $display("%0d changed and released: n=%b", $time, n);
    #39 force v[0] = 1'b1;
    #1 $display("%0d bit 0 forced: v=%b", $time, v);
    #1 c = 2'b10;     // due on v[1] at 217
    #2 release v[0];
    #1 $display("%0d bit 0 released: v=%b", $time, v);
    #3 $display("%0d bit 1 changed: v=%b", $time, v);
    $finish;
  end
endmodule
