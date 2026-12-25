// 13.4.1: a function that returns a value may be called as a statement; that is
// legal and draws a warning.
module top;
  initial begin
    $clog2(10);
    $display("done");
  end
endmodule
