// 20.7: a bounded queue reports its current state, not its bound.
module top;
  int q[$:9];
  initial begin
    $display("empty: right %0d size %0d", $right(q), $size(q));
    q.push_back(1);
    q.push_back(2);
    $display("two: right %0d size %0d", $right(q), $size(q));
  end
endmodule
