// disable soft follows the priorities of the classes: in a derived class it discards the soft
// constraints of the base class, in the base class it leaves those of the derived class
// (18.5.13.2, 18.5.13.1).
module t;
  class B;
    rand bit [1:0] x, y;
    constraint b { soft x == 1; disable soft y; }
  endclass

  class D extends B;
    constraint d { disable soft x; soft y == 2; }
  endclass

  D d;
  bit x_seen[4], y_seen[4];
  bit failed;

  initial begin
    d = new;
    repeat (1000) begin
      if (d.randomize() != 1) failed = 1;
      x_seen[d.x] = 1;
      y_seen[d.y] = 1;
    end
    if (failed) $display("a call failed");
    $write("x:");
    foreach (x_seen[i]) if (x_seen[i]) $write(" %0d", i);
    $write("\ny:");
    foreach (y_seen[i]) if (y_seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
