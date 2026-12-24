// $fmonitor, $fmonitorb, $fmonitoro and $fmonitorh differ only in the default radix.
module top;
  logic [7:0] vd, vb, vo, vh;

  initial begin
    $fmonitor(1, vd);
    vd = 8'hA5;
    #10 $fmonitorb(1, vb);
    vb = 8'hA5;
    #10 $fmonitoro(1, vo);
    vo = 8'hA5;
    #10 $fmonitorh(1, vh);
    vh = 8'hA5;
    #10 $finish;
  end
endmodule
