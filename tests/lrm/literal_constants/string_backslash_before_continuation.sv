// 5.9.1: before a newline, \\ is an escaped backslash, and the third backslash
// starts the line continuation.
module t;
  initial begin
    $display("one \\\
two");
  end
endmodule
