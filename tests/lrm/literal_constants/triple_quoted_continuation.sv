// 5.9, 5.9.1: in a triple-quoted string an escaped newline is ignored, as in a
// quoted string, and after \\ the newline is not escaped and stays.
module t;
  initial begin
    $display("""one \
two""");
    $display("""three\\
four""");
  end
endmodule
