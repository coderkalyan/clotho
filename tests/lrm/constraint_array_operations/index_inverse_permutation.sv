// A permutation and its inverse of 32 elements, each index random (18.5.7.1): q[p[i]] == i for
// all i has the solutions where p is a permutation and q its inverse, and p[q[i]] == i adds
// none. An index of 32 or more selects no element, so it is no solution, also where the
// constraints do not bound the indexes.
module t;
  class One;
    rand bit [5:0] p[32], q[32];
    constraint c {
      foreach (p[i]) p[i] < 32;
      foreach (q[i]) q[i] < 32;
      foreach (p[i]) q[p[i]] == i;
    }
  endclass

  class Both;
    rand bit [5:0] p[32], q[32];
    constraint c {
      foreach (p[i]) q[p[i]] == i;
      foreach (q[i]) p[q[i]] == i;
    }
  endclass

  One one = new;
  Both both = new;
  bit [5:0] last[32];
  int failed, wrong, same;

  function void check(bit [5:0] p[32], bit [5:0] q[32]);
    for (int i = 0; i < 32; i++)
      if (p[i] > 31 || q[i] > 31 || q[p[i]] != i || p[q[i]] != i) wrong++;
    if (p == last) same++;
    last = p;
  endfunction

  initial begin
    repeat (10) begin
      if (!one.randomize()) failed++;
      else check(one.p, one.q);
      if (!both.randomize()) failed++;
      else check(both.p, both.q);
    end
    $display("failed %0d, wrong %0d, repeated %0d", failed, wrong, same);
  end
endmodule
