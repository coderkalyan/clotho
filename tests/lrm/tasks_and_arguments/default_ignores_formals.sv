module top;
  int a = 7;
  task show(int a, int b = a);
    $display("a=%0d b=%0d", a, b);
  endtask
  initial show(1);
endmodule
