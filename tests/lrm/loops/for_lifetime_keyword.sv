// 12.7, Syntax 12-5: a loop variable declaration takes no lifetime keyword.
module t;
  initial begin
    for (automatic int i = 0; i < 2; i++) $display("first %0d", i);
  end
endmodule
