// 7.10.5: push_back() on a full bounded queue puts the new element beyond the
// bound, so that element is discarded, with a warning.
module top;
  int q[$:2] = {1, 2, 3};

  initial begin
    q.push_back(4);
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  end
endmodule
