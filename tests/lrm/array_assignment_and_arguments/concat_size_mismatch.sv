module top;
  int a [2];
  int d [];
  initial begin
    d = '{7, 8, 9};
    a = {d, 1};
    $display("done");
    $finish;
  end
endmodule
