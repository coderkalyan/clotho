// 28.11, 10.3.4: each driving strength, for 1 and for 0; strong when none is given.
module top;
  wire (supply1, supply0) su1 = 1'b1, su0 = 1'b0;
  wire (strong1, strong0) st1 = 1'b1, st0 = 1'b0;
  wire (pull1, pull0) pu1 = 1'b1, pu0 = 1'b0;
  wire (weak1, weak0) we1 = 1'b1, we0 = 1'b0;
  wire df1 = 1'b1, df0 = 1'b0;
  initial begin
    #1;
    $display("supply %v %v", su1, su0);
    $display("strong %v %v", st1, st0);
    $display("pull %v %v", pu1, pu0);
    $display("weak %v %v", we1, we0);
    $display("default %v %v", df1, df0);
  end
endmodule
