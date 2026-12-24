// A $strobe called in the Reactive region prints after the Re-NBA region.
module top;
  tb p ();
endmodule

program tb;
  int v;

  initial begin
    #10 v = 1;
    $strobe("v=%0d", v);
    v <= 2;
    #10 $finish;
  end
endprogram
