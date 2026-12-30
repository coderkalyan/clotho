// 18.6.3: when randomize() fails, the random variables keep their previous
// values. That includes array elements that no constraint mentions.
module top;
  class C;
    rand int d[];
    rand int q[$];
    rand bit x;
  endclass

  C p = new;
  int ok, kept_d, kept_q;

  initial begin
    p.d = '{11, 12, 13, 14};
    for (int i = 0; i < 3; i++) p.q.push_back(21 + i);
    ok = p.randomize() with { x == 0; x == 1; };
    foreach (p.d[i]) if (p.d[i] == 11 + i) kept_d++;
    foreach (p.q[i]) if (p.q[i] == 21 + i) kept_q++;
    $display("ok=%0d", ok);
    $display("d: size=%0d kept=%0d", p.d.size(), kept_d);
    $display("q: size=%0d kept=%0d", p.q.size(), kept_q);
  end
endmodule
