// A variable declared in a for loop is automatic, also in a static procedure, so $strobe cannot use it.
module top;
  initial begin
    for (int i = 0; i < 3; i = i + 1)
      $strobe("i=%0d", i);
    #10 $finish;
  end
endmodule
