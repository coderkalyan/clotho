// 35.8, 35.9: calls of an exported task are like calls of any other task.
module t;
  int b = 1;
  int c;
  export "DPI-C" task wait_add;
  export "DPI-C" linked_tk = task quick;
  task wait_add(input int a, inout int x, output int y);
    #5 x = x + a;
    #5 y = x * 2;
  endtask
  task quick(output int y);
    y = 99;
  endtask
  initial begin
    wait_add(3, b, c);
    $display("time %0d b=%0d c=%0d", $time, b, c);
    quick(c);
    $display("time %0d c=%0d", $time, c);
  end
  initial #7 $display("time %0d b=%0d", $time, b);
endmodule
