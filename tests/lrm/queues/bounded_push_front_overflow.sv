// 7.10.5, 7.10.3: push_front() on a full bounded queue is carried out as if there
// were no bound; it is the old last element that is discarded, with a warning.
module top;
  int q[$:2] = {1, 2, 3};

  initial begin
    q.push_front(9);
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  end
endmodule
