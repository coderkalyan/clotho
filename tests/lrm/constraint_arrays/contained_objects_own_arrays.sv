// One call randomizes the arrays of three objects. Each constraint reads only
// variables of its own object, so p and q use their own k and limit: element k
// is 3 and the others are below the limit.
module top;
  class Inner;
    rand bit [1:0] a[3];
    int k;
    int limit;
    constraint c {
      a[k] == 3;
      foreach (a[i]) i != k -> a[i] < limit;
    }
    function new(int k, int limit);
      this.k = k;
      this.limit = limit;
    endfunction
  endclass

  class Outer;
    rand Inner p, q;
    rand bit [1:0] a[2];
    constraint c { foreach (a[i]) a[i] > i; }
    function new();
      p = new(0, 2);
      q = new(2, 3);
    endfunction
  endclass

  Outer o;
  bit [3:0] seen_p[3], seen_q[3], seen_o[2];
  bit [15:0] seen_pair;  // indexed by {p.a[1], q.a[1]}
  int fails;

  initial begin
    o = new;
    repeat (600) begin
      if (o.randomize() != 1) fails++;
      foreach (seen_p[i]) seen_p[i][o.p.a[i]] = 1;
      foreach (seen_q[i]) seen_q[i][o.q.a[i]] = 1;
      foreach (seen_o[i]) seen_o[i][o.a[i]] = 1;
      seen_pair[{o.p.a[1], o.q.a[1]}] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen_p[i]) $display("p.a[%0d] seen=%b", i, seen_p[i]);
    foreach (seen_q[i]) $display("q.a[%0d] seen=%b", i, seen_q[i]);
    foreach (seen_o[i]) $display("a[%0d] seen=%b", i, seen_o[i]);
    $display("pairs seen=%b", seen_pair);
  end
endmodule
