module top;
  int d [];
  initial begin
    d = '{1, 2};
    d = {};
    $display("cleared: %0d", d.size());
    $finish;
  end
endmodule
