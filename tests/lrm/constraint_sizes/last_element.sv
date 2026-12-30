// q[$] is the last element of the queue with the size that this call has chosen.
// The other elements are not constrained, also not the one that was last before.
module top;
  class C;
    int n;
    rand bit [7:0] q[$];
    constraint sizes { q.size() == n; }
    constraint last { q[$] == 77; }
  endclass

  C c;
  int fails, wrong_size, wrong_last, others;

  // old_last is the index of the last element before the first call
  task run(int n, int old_last);
    c.n = n;
    fails = 0;
    wrong_size = 0;
    wrong_last = 0;
    others = 0;
    repeat (50) begin
      if (c.randomize() != 1) fails++;
      if (c.q.size() != n) wrong_size++;
      else begin
        if (c.q[n - 1] != 77) wrong_last++;
        if (c.q[old_last] != 77) others++;
      end
    end
    $display("n=%0d fails=%0d wrong_size=%0d wrong_last=%0d q[%0d] is random: %0d", n, fails,
             wrong_size, wrong_last, old_last, others > 0);
  endtask

  initial begin
    c = new;
    c.q = {1};
    run(3, 0);
    run(5, 2);
  end
endmodule
