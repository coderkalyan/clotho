// 10.9.1: if more than one type key matches an element, the last value is used.
module top;
  typedef int word_t;
  int a [2];
  initial begin
    a = '{int:1, word_t:2};
    $display("%0d %0d", a[0], a[1]);
  end
endmodule
