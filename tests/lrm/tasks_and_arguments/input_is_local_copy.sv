module top;
  int g = 4;
  task change(input int a);
    a = a + 1;
    $display("inside %0d", a);
  endtask
  initial begin
    change(g);
    $display("outside %0d", g);
  end
endmodule
