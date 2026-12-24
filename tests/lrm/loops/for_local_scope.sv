// 12.7.1: a declared loop variable is local to its loop.
module t;
  int i;

  initial begin
    i = 42;
    for (int i = 0; i < 2; i++) $display("first %0d", i);
    for (byte i = 7; i < 9; i++) $display("second %0d", i);
    $display("after %0d", i);
  end
endmodule
