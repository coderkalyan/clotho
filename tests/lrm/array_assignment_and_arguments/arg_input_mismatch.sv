module top;
  int d [];
  task automatic take(input int v [2]);
  endtask
  initial begin
    d = '{7, 8, 9};
    take(d);
    $display("done");
    $finish;
  end
endmodule
