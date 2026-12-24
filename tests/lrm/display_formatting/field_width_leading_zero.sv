// %04d is the width 4: decimal and string values are still padded with spaces,
// unlike in C.
module top;
  initial begin
    $display("decimal [%04d]", 5);
    $display("string [%04s]", "a");
  end
endmodule
