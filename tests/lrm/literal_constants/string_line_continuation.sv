// 5.9: a backslash and the newline after it are ignored, and nothing else is: the
// blanks that start the next line belong to the string.
module t;
  initial begin
    $display("one\
   two");
    $display("three\n\
four");
  end
endmodule
