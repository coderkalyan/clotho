// 20.7: a variable dimension on an array whose first dimension is a queue.
module top;
  int q[$][5];
  initial begin
    q.push_back('{1, 2, 3, 4, 5});
    q.push_back('{6, 7, 8, 9, 10});
    for (int n = 0; n <= 4; n++) begin
      $display("%0d: left %0d right %0d low %0d high %0d increment %0d size %0d", n,
               $left(q, n), $right(q, n), $low(q, n), $high(q, n),
               $increment(q, n), $size(q, n));
    end
  end
endmodule
