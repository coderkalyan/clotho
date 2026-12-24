module counter;
  task count(output int r);
    int n;
    n = n + 1;
    r = n;
  endtask
endmodule

module top;
  int y;
  counter a();
  counter b();
  initial begin
    a.count(y);
    a.count(y);
    $display("a %0d", y);
    b.count(y);
    $display("b %0d", y);
  end
endmodule
