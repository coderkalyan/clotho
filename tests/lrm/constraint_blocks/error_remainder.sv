// A combination with a remainder by a random 0 is not a solution, and the call does not
// fail (request: ruling on evaluation errors; 11.4.3).
module t;
  class C;
    rand bit [1:0] a, b;
    constraint c { a % b == a; }
  endclass

  C c;
  bit seen[4][4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.a][c.b] = 1;
    end
    $display("failed: %0d", failed);
    $write("ab:");
    foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
  end
endmodule
