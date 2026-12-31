// A reduction over a state queue uses the size and the values the queue has at each call
// (18.3, 18.5.7.2).
module t;
  class C;
    rand int n;
    bit [3:0] q[$] = '{1, 2};
    constraint c { n == q.sum() with (int'(item)); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("first: %0d %0d", ret, c.n);
    c.q.push_back(10);
    ret = c.randomize();
    $display("element added: %0d %0d", ret, c.n);
    c.q[0] = 5;
    ret = c.randomize();
    $display("element changed: %0d %0d", ret, c.n);
  end
endmodule
