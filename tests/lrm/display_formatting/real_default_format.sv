// A real without a format specification prints as with %g.
module top;
  initial begin
    $display(1.6,,0.0);
    $display(1.5e10);
  end
endmodule
