// $fstrobe requires a descriptor, although $strobe may be called without arguments.
module top;
  initial begin
    $fstrobe;
    #10 $finish;
  end
endmodule
