// A size cast takes an integral operand; an unpacked array of that many bits is not one.
module top;
  byte a [2];
  shortint y;
  initial begin
    y = 16'(a);
    $display("done");
  end
endmodule
