// Two names of one event in a control make one update; the finished control stays finished
// when the same variable waits for another event.
module t;
  event a, b, c, same_a;
  int x = 0;
  initial begin
    same_a = a;
    x <= @(a or same_a) 1;
    #1 -> a;
    #1 $display("released by a: %0d", x);
    x <= @(c) 5;
    #1 -> a;
    #1 $display("a again: %0d", x);
    -> c;
    #1 $display("released by c: %0d", x);
    b = c;
    x <= @(b or c) 7;
    #1 -> c;
    #1 $display("released by b or c: %0d", x);
    x <= @(a) 9;
    #1 -> c;
    #1 $display("c again: %0d", x);
  end
endmodule
