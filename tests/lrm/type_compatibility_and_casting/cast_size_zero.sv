// A cast to size zero is an error.
module top;
  parameter P = 4;
  int x, y;
  initial begin
    y = (P - 4)'(x);
    $display("done");
  end
endmodule
