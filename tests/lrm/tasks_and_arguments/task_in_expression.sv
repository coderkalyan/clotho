module top;
  int x;
  int y;
  task twice(input int a);
    y = 2 * a;
  endtask
  initial begin
    x = twice(4);
    $display("y=%0d", y);
  end
endmodule
