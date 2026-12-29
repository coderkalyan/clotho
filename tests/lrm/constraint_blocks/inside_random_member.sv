// A scalar random variable is a member of an inside set, and the constraint restricts it too
// (LRM 11.4.13, 18.3). The solutions are the triples with x equal to a or to b: 64 - 36 = 28.
module t;
  class C;
    rand bit [1:0] x, a, b;
    constraint c { x inside {a, b}; }
  endclass

  C c;
  bit seen[4][4][4];
  bit failed;
  int n;

  initial begin
    c = new;
    repeat (3000) begin
      if (c.randomize() != 1 || (c.x != c.a && c.x != c.b)) failed = 1;
      seen[c.x][c.a][c.b] = 1;
    end
    n = 0;
    foreach (seen[i, j, k]) if (seen[i][j][k]) n++;
    $display("failed: %0d", failed);
    $display("triples: %0d", n);
  end
endmodule
