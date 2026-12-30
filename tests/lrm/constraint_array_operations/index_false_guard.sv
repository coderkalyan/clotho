// A false state guard eliminates the constraint (18.5.12), and with it the limit that the array
// puts on its random index. The index then takes all its values.
module t;
  class C;
    rand bit [2:0] i;
    bit on;
    bit [3:0] a[2] = '{5, 1};
    constraint c { on -> a[i] == 5; }
  endclass

  C c;
  bit failed;
  bit seen[8];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.i] = 1;
    end
    $display("failed: %0d", failed);
    $write("i:");
    foreach (seen[k]) if (seen[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
