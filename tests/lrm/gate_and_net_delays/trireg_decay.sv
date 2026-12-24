// 28.16.2, 28.16.2.1: the first two delays of a trireg net are for driven changes to 1
// and to 0. The third is the time from the driver's turn-off to the change of a stored
// 1 or 0 to x; the net never shows z.
module top;
  logic d = 1, en = 1;
  trireg #(4, 6, 50) c;
  assign c = en ? d : 1'bz;
  always @(c) if ($time >= 100) $display("%0d c=%b", $time, c);
  initial begin
    #100 en = 0;      // a stored 1 decays
    #100 d = 0;
    #10 en = 1;       // x to 0
    #20 en = 0;       // a stored 0 decays
    #70 d = 1;
    #10 en = 1;       // x to 1
    #20 d = 0;        // 1 to 0
    #20 d = 1;        // 0 to 1
    #20 $finish;
  end
endmodule
