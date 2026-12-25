// Changes to, from and between x and z are changes; x assigned over x is not.
module top;
  logic v;

  initial begin
    $monitor("%0d: %b", $time, v);
    v = 1'b1;
    #10 v = 1'bx;
    #10 v = 1'bx;
    #10 v = 1'bz;
    #10 v = 1'b0;
    #10 v = 1'bx;
    #10 $finish;
  end
endmodule
