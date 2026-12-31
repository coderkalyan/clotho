// The size of one array can be a reduction over another random array (18.4, 18.5.7.2).
module t;
  class C;
    rand bit [1:0] r[2];
    rand bit d[];
    constraint c { d.size() == r.sum() with (int'(item)); }
  endclass

  C c;
  bit failed, wrong;
  bit seen[8];

  initial begin
    c = new;
    repeat (5000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.d.size() != int'(c.r[0]) + int'(c.r[1])) wrong = 1;
      else seen[c.d.size()] = 1;
    end
    $display("failed: %0d", failed);
    $display("size differs from sum: %0d", wrong);
    $write("sizes:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
