module top;
  int y = 1;
  task automatic inner(input int a);
    a = a + 1;
    $display("a=%0d", a);
  endtask
  task automatic outer(const ref int r);
    inner(r);
  endtask
  initial outer(y);
endmodule
