// Under a random guard an index into a random array is limited to the array only where the
// element is needed (18.5.5, 18.5.12, Figure 18-3, and the ruling on random indexes).
module t;
  class C;
    rand bit b;
    rand bit [1:0] y;
    rand bit [1:0] a[3];
    constraint c { b -> a[y] == 3; }
  endclass

  C c = new;
  bit [3:0] seen[2];
  int failed;

  initial begin
    repeat (400) begin
      if (!c.randomize()) failed++;
      else if (c.b && c.a[c.y] != 3) failed++;
      else seen[c.b][c.y] = 1;
    end
    $display("failed %0d, y with b 0: %4b, with b 1: %4b", failed, seen[0], seen[1]);
  end
endmodule
