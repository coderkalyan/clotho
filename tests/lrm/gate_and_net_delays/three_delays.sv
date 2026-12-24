// 28.16, Table 28-9: every from-to row of the table for three delays (rise 7, fall 4,
// to z 9; to x the smallest, 4). The new value alone selects the delay.
module top;
  logic d = 0, en = 1;
  wire y;
  bufif1 #(7, 4, 9) g(y, d, en);
  always @(y) if ($time >= 100) $display("%0d y=%b", $time, y);
  initial begin
    #100 d = 1;       // 0 to 1
    #20 d = 0;        // 1 to 0
    #20 en = 0;       // 0 to z
    #20 en = 1;       // z to 0
    #20 d = 1'bx;     // 0 to x
    #20 d = 1;        // x to 1
    #20 en = 0;       // 1 to z
    #20 en = 1;       // z to 1
    #20 d = 1'bx;     // 1 to x
    #20 d = 0;        // x to 0
    #20 d = 1'bx;     // 0 to x
    #20 en = 0;       // x to z
    #20 en = 1;       // z to x
    #20 $finish;
  end
endmodule
