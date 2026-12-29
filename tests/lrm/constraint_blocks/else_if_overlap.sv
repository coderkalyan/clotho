// An else branch applies only where the conditions before it are false, although m=0 also
// satisfies the second condition (18.5.6).
module t;
  class C;
    rand bit [1:0] m, v;
    constraint c {
      if (m < 1) v == 1;
      else if (m < 2) v == 2;
      else v == 3;
    }
  endclass

  C c;
  bit seen[4][4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.m][c.v] = 1;
    end
    $display("failed: %0d", failed);
    $write("mv:");
    foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
  end
endmodule
