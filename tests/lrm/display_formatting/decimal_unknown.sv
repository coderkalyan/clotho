// %d of a value with x or z bits is a single letter: lowercase when all bits
// agree, uppercase otherwise, x before z, right-justified in the usual field.
module top;
  initial begin
    $display(":%d:", 12'bx);
    $display(":%d:", 12'bz);
    $display(":%d:", 12'h0x5);
    $display(":%d:", 12'h0z5);
    $display(":%d:", 12'hxz5);
    $display(":%d:", 12'hxxz);
    $display(":%d:", 1'bx);
    $display(":%0d:", 12'h0x5);
  end
endmodule
