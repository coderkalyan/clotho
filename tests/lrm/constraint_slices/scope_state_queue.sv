// In std::randomize() with, a queue that is not an argument is state (18.12.1), and so are the
// bounds of a slice of it. x is the element that the slice adds to the set, and n the sum.
module t;
  int q[$] = {1, 2, 4, 8};

  task automatic show(int lo, int hi);
    int n, x, ret;
    ret = std::randomize(n, x) with {
      n == q[lo:hi].sum();
      x inside {q[hi:$]};
      x < 8;
    };
    $display("[%0d:%0d] returned %0d: n %0d, x %0d", lo, hi, ret, n, x);
  endtask

  initial begin
    show(1, 2);
    show(-1, 2);
    void'(q.pop_front());
    show(0, 1);
  end
endmodule
