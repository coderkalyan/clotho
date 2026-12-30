// 6.20.7, 7.10.1: $ belongs to the queue whose select it is written in. In a bound of a slice
// of q that selects from s, the $ of that select is the last index of s.
module top;
  int q[$] = {10, 11, 12, 13, 14};
  int s[$] = {3, 1, 0};
  int r[$];

  initial begin
    r = q[s[$-1]:$];
    $display("%p", r);
    r = q[s[$]:s[$-1]];
    $display("%p", r);
    r = q[$-s[$-1]:$];
    $display("%p", r);
    r = q[s[$-1] +: 2];
    $display("%p", r);
  end
endmodule
