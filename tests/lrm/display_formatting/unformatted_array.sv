// An unpacked array of anything but byte needs a format specification.
module top;
  int a [2] = '{104, 105};
  initial begin
    $display(a);
  end
endmodule
