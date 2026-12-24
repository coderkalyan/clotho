// 12.4: a real condition is tested for being zero, not converted to an integer.
module top;
  real quarter = 0.25;
  real zero    = 0.0;

  initial begin
    if (quarter) $display("0.25 true"); else $display("0.25 false");
    if (zero)    $display("0.0 true");  else $display("0.0 false");
  end
endmodule
