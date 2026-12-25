// 6.20.7, 7.10: an expression can hold the $ of two queues, each with the value for
// the select it is written in.
module top;
  int idx[$] = {2, 0};
  int q[$] = {10, 20, 30, 40};

  initial begin
    $display("inner then outer %0d", q[idx[$] + $]);
    $display("outer then inner %0d", q[$ - idx[$-1]]);
  end
endmodule
