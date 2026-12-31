// An enum array can be reduced without a with clause. The result has the width of the enum, here
// 2 bits, and need not be a named constant, while the elements must be (7.12.3, 18.3, ruling).
module t;
  typedef enum bit [1:0] {A = 1, B = 2} letter;

  class C;
    rand letter wraps[2], unnamed[2];
    constraint c { wraps.sum() == 0; unnamed.sum() == 3; }
  endclass

  C c;
  bit failed;
  bit [15:0] seen_wraps, seen_unnamed;

  function automatic void show(string name, bit [15:0] seen);
    $write("%s:", name);
    for (int i = 0; i < 16; i++) if (seen[i]) $write(" %0d%0d", i / 4, i % 4);
    $write("\n");
  endfunction

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen_wraps[{c.wraps[0], c.wraps[1]}] = 1;
      seen_unnamed[{c.unnamed[0], c.unnamed[1]}] = 1;
    end
    $display("failed: %0d", failed);
    show("sum 0", seen_wraps);
    show("sum 3", seen_unnamed);
  end
endmodule
