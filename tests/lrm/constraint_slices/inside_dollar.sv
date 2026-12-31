// Inside a set, $ in a bound of a queue slice is still the last index of the queue (7.10). It is
// not the highest value of the type of x, which it is in a value range such as [5:$] (11.4.13).
module t;
  class C;
    rand bit [3:0] x, y;
    bit [3:0] q[$] = {3, 5, 7};
    constraint c {
      x inside {q[$-1:$]};
      y inside {[13:$]};
    }
  endclass

  C c;
  bit failed;
  bit seen_x[16], seen_y[16];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen_x[c.x] = 1;
      seen_y[c.y] = 1;
    end
    $display("failed %0d", failed);
    $write("slice:");
    foreach (seen_x[i]) if (seen_x[i]) $write(" %0d", i);
    $write("\nvalue range:");
    foreach (seen_y[i]) if (seen_y[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
