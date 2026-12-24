// $fstrobe, $fstrobeb, $fstrobeo and $fstrobeh differ only in the default radix.
module top;
  logic [7:0] v;

  initial begin
    v = 8'h00;
    $fstrobe(1, v);
    v = 8'hA5;
    #10 v = 8'h00;
    $fstrobeb(1, v);
    v = 8'hA5;
    #10 v = 8'h00;
    $fstrobeo(1, v);
    v = 8'hA5;
    #10 v = 8'h00;
    $fstrobeh(1, v);
    v = 8'hA5;
    #10 $finish;
  end
endmodule
