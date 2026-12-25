// $strobe, $strobeb, $strobeo and $strobeh differ only in the default radix.
module top;
  logic [7:0] v;

  initial begin
    v = 8'h00;
    $strobe(v);
    v = 8'hA5;
    #10 v = 8'h00;
    $strobeb(v);
    v = 8'hA5;
    #10 v = 8'h00;
    $strobeo(v);
    v = 8'hA5;
    #10 v = 8'h00;
    $strobeh(v);
    v = 8'hA5;
    #10 $finish;
  end
endmodule
