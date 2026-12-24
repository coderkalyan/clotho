module top;
  int g = 1;
  task show(int a = g);
    $display("a=%0d", a);
  endtask
  initial begin
    show();
    g = 2;
    show();
  end
endmodule
