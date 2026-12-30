// A random guard and the unique group it implies are solved together, and every legal
// combination is equally likely (18.5.9). Four combinations have s == 0 and two have s == 1.
module t;
  class C;
    rand bit s, a, b;
    constraint u { s -> unique {a, b}; }
  endclass

  C c;
  int guarded;
  bit failed;

  initial begin
    c = new;
    repeat (6000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.s) guarded++;
    end
    $display("failed: %0d", failed);
    if (guarded > 1750 && guarded < 2250) $display("guard true in a third: ok");
    else $display("guard true in a third: wrong");
  end
endmodule
