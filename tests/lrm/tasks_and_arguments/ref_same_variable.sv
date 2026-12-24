module top;
  int y = 1;
  task automatic both(ref int a, ref int b);
    a = 2;
    $display("b=%0d", b);
  endtask
  initial both(y, y);
endmodule
