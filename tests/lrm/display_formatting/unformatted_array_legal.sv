// The legal counterpart of unformatted_array.
module top;
  byte a [2] = '{104, 105};
  initial begin
    $display(a);
  end
endmodule
