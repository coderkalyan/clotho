// Reductions over two arrays in the body of a foreach, each of which every iteration reads
// (18.5.7, 18.5.7.2).
module t;
  class C;
    int s[2] = '{3, 4};
    int u[3] = '{10, 20, 30};
    rand int a[4], b[4];
    constraint c {
      foreach (a[i]) {
        a[i] == s.sum() + i;
        b[i] == u.sum() + i;
      }
    }
  endclass

  C c = new;
  bit failed, wrong;

  initial begin
    repeat (20) begin
      if (!c.randomize()) failed = 1;
      foreach (c.a[i]) if (c.a[i] != 7 + i || c.b[i] != 60 + i) wrong = 1;
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
  end
endmodule
