// Members of the same enumeration differ, and each still takes only named values. Three
// members therefore share out the three names (18.3, 18.5.4).
module t;
  typedef enum bit [1:0] {RED = 0, GREEN = 1, BLUE = 3} color_t;

  class C;
    rand color_t e, f, g;
    constraint u { unique {e, f, g}; }
  endclass

  C c;
  bit [3:0] used;
  bit bad;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) bad = 1;
      used = 0;
      used[c.e] = 1;
      used[c.f] = 1;
      used[c.g] = 1;
      if (used != 4'b1011) bad = 1;
    end
    $display("wrong: %0d", bad);
  end
endmodule
