// The first and last satisfying elements of a queue, one entry each, in queue order
// also after changes at its front (7.12.1, 7.10).
module top;
  int q[$] = '{99, 21, 25, 32};
  int r[$];
  initial begin
    void'(q.pop_front());
    q.push_front(10);
    q.push_back(43);
    r = q.find_first(x) with (x > 15 && x < 40);
    $display("first: size %0d value %0d", r.size(), r[0]);
    r = q.find_first_index(x) with (x > 15 && x < 40);
    $display("first_index: size %0d value %0d", r.size(), r[0]);
    r = q.find_last(x) with (x > 15 && x < 40);
    $display("last: size %0d value %0d", r.size(), r[0]);
    r = q.find_last_index(x) with (x > 15 && x < 40);
    $display("last_index: size %0d value %0d", r.size(), r[0]);
  end
endmodule
