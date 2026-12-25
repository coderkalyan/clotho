// A cast to a negative size is an error.
module top;
  parameter P = 4;
  int x, y;
  initial begin
    y = (P - 5)'(x);
    $display("done");
  end
endmodule
