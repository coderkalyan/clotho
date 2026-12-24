// 9.4.2.2, example 2: a variable that the statement both assigns and reads is
// waited for (always_comb leaves it out). The statement's own assignment happens
// while the process is not waiting, so it does not run the statement again.
module top;
  int a = 0, tmp = 0, y = 0;

  always @* begin
    tmp = a;
    y = tmp;
    $display("ran at %0d", $time);
  end

  initial begin
    #1 a = 1;
    #1 tmp = 7;
  end
endmodule
