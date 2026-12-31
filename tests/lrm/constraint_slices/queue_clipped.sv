// An indexed slice that leaves a queue is cut like q[a:b] (7.10.1, ruling). q[3 +: 2] is q[3:4],
// which has only q[3] here, and q[-1 +: 2] and q[0 -: 2] are both q[-1:0], which is q[0:0].
// Completely outside the queue the slice is empty.
module t;
  class C;
    rand int plus, minus;
    int q[$] = {1, 2, 4, 8};
    int first, last;
    constraint c {
      plus == q[first +: 2].sum();
      minus == q[last -: 2].sum();
    }
  endclass

  C c;

  task automatic show(int first, int last);
    int ret;
    c.first = first;
    c.last = last;
    ret = c.randomize();
    $display("returned %0d: q[%0d +: 2] %0d, q[%0d -: 2] %0d",
             ret, first, c.plus, last, c.minus);
  endtask

  initial begin
    c = new;
    show(3, 0);
    show(-1, 4);
    show(4, -1);
  end
endmodule
