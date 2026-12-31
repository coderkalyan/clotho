// A random index outside the array is allowed where the element is not needed: under a random
// condition that is false, and beside a true operand of ||, on either side of it. This is a
// ruling from 18.5.7.1 and Figure 18-3.
module t;
  class C;
    rand bit b;
    rand bit [2:0] i, j, k;
    int a[4] = '{5, 0, 0, 0};
    constraint implication { b -> a[i] == 5; }
    constraint after { j > 3 || a[j] == 5; }
    constraint ahead { a[k] == 5 || k > 3; }
  endclass

  C c;
  bit failed;
  bit [7:0] seen_i[2], seen_j, seen_k;

  function automatic void show(string name, bit [7:0] seen);
    $write("%s:", name);
    for (int n = 0; n < 8; n++) if (seen[n]) $write(" %0d", n);
    $write("\n");
  endfunction

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen_i[c.b][c.i] = 1;
      seen_j[c.j] = 1;
      seen_k[c.k] = 1;
    end
    $display("failed: %0d", failed);
    show("condition false", seen_i[0]);
    show("condition true", seen_i[1]);
    show("element after ||", seen_j);
    show("element before ||", seen_k);
  end
endmodule
