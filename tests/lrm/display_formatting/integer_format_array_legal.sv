// The legal counterpart of integer_format_array: an element is integral.
module top;
  byte a [2] = '{104, 105};
  initial begin
    $display("%h", a[1]);
  end
endmodule
