// Without a format specification, an unpacked array of byte prints as text,
// also in a form of the task with another radix.
module top;
  byte b [0:1] = '{8'h79, 8'h6f};
  initial begin
    $display(b, "|");
    $displayh(b, "|");
  end
endmodule
