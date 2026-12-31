// A slice of rows in a set is traversed down to its singular values (11.4.13), so the set has
// every element of the selected rows (7.4.5).
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] m[3][2] = '{'{1, 2}, '{3, 4}, '{5, 6}};
    int p;
    constraint c { x inside {m[p +: 2]}; }
  endclass

  C c;

  task automatic show(int p);
    bit failed;
    bit seen[16];
    c.p = p;
    repeat (300) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $write("m[%0d +: 2] failed %0d:", p, failed);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(1);
    show(0);
  end
endmodule
