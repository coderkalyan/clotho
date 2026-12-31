// q[$] is the last element (7.10), so q[k] is the same variable when k is the
// last position.
module queue_last_element;
  int q[$];
  int ok;

  initial
    for (int k = 0; k < 3; k++) begin
      q = '{10, 12, 25};
      ok = std::randomize(q[$]) with {
        q[$] inside {[0:50]};
        q[$] + q[k] == 40;
      };
      $display("k=%0d ok=%0d size=%0d q=%0d %0d %0d", k, ok, q.size(),
               q[0], q[1], q[2]);
    end
endmodule
