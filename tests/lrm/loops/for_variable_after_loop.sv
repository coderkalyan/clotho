// 12.7.1: a declared loop variable is not visible after the loop.
module t;
  initial begin
    for (int i = 0; i < 2; i++) $display("first %0d", i);
    $display("after %0d", i);
  end
endmodule
