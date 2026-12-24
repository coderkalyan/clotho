// A percent sign written as an escape sequence is the same character, so it
// starts a format specification.
module top;
  initial begin
    $display("octal \045d", 8'd5);
    $display("hex \x25h", 8'd5);
  end
endmodule
