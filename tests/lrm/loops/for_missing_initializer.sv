// 12.7, Syntax 12-5: a variable declared in the loop needs an initializer.
module t;
  initial begin
    for (int i; i < 2; i++) $display("first %0d", i);
  end
endmodule
