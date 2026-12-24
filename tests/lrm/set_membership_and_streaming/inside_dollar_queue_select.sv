// 6.20.7: inside a queue select in the set, $ is the last element, not a range limit.
module top;
  int q [$] = '{3, 7, 12};
  int a;
  initial begin
    a = 12;
    $display("%0d value %b range %b", a, a inside {q[$]}, a inside {[q[0]:q[$]]});
    a = 13;
    $display("%0d value %b range %b", a, a inside {q[$]}, a inside {[q[0]:q[$]]});
  end
endmodule
