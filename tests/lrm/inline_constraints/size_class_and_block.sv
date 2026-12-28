// A size constraint of the class and one of the block decide the size together. A call never
// fails because a size was chosen without the block (18.4, 18.7).
module t;
  class C;
    rand bit data[];
    constraint sizes { data.size() inside {[2:6]}; }
  endclass

  C c;
  int ret;
  bit seen[10];
  bit ok;

  // Sizes 5 and 6 both have at least 32 of the 96 combinations of size and elements, so 200
  // calls miss one of them with probability below 1e-30.
  initial begin
    c = new;
    ok = 1;
    repeat (200) begin
      ret = c.randomize() with { data.size() > 4; };
      if (ret != 1 || c.data.size() < 5 || c.data.size() > 6) ok = 0;
      else seen[c.data.size()] = 1;
    end
    $write("returned 1: %0d, sizes:", ok);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
