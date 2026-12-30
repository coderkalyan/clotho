// The operator | always uses both operands (11.3.5), and a condition must have a value. In both
// places a random index outside the array is excluded (ruling), whatever the other side is.
module t;
  class C;
    rand bit flag;
    rand bit [2:0] i, k;
    int a[4] = '{5, 0, 0, 0};
    constraint bitwise { (i > 3) | (a[i] == 5); }
    constraint condition { (a[k] == 5) -> flag; }
  endclass

  C c;
  bit failed;
  bit [7:0] seen_i, seen_k;

  function automatic void show(string name, bit [7:0] seen);
    $write("%s:", name);
    for (int n = 0; n < 8; n++) if (seen[n]) $write(" %0d", n);
    $write("\n");
  endfunction

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen_i[c.i] = 1;
      seen_k[c.k] = 1;
    end
    $display("failed: %0d", failed);
    show("beside |", seen_i);
    show("in a condition", seen_k);
  end
endmodule
