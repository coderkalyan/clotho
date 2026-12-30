// A random index of a queue is limited to the elements it holds, of a rand queue and of one
// that is state, at the size each has in the call (7.10, 18.5.7.1, ruling).
module t;
  class C;
    rand bit [2:0] i, j;
    rand bit [3:0] q[$];
    bit [3:0] s[$];
    constraint c { q[i] == 9; s[j] != 0; }
  endclass

  C c;
  bit failed, wrong;
  bit seen_i[8], seen_j[8];

  initial begin
    c = new;
    c.q = '{0, 0, 0};
    c.s = '{5, 0};
    repeat (400) begin
      if (c.randomize() != 1) failed = 1;
      if (c.i >= c.q.size() || c.j >= c.s.size()) wrong = 1;
      else if (c.q[c.i] != 9 || c.s[c.j] == 0) wrong = 1;
      seen_i[c.i] = 1;
      seen_j[c.j] = 1;
    end
    $write("failed: %0d, wrong: %0d, i:", failed, wrong);
    foreach (seen_i[k]) if (seen_i[k]) $write(" %0d", k);
    $write(", j:");
    foreach (seen_j[k]) if (seen_j[k]) $write(" %0d", k);
    $write("\n");

    c.s.push_back(7);
    failed = 0;
    wrong = 0;
    seen_j = '{default: 0};
    repeat (400) begin
      if (c.randomize() != 1) failed = 1;
      if (c.j >= c.s.size() || c.s[c.j] == 0) wrong = 1;
      seen_j[c.j] = 1;
    end
    $write("after push_back, failed: %0d, wrong: %0d, j:", failed, wrong);
    foreach (seen_j[k]) if (seen_j[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
