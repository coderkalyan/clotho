// The restricted form of the list in a unique group has no value ranges.
module t;
  class C;
    rand int a;
    rand int v[3];
    constraint u { unique {a, [1:2]}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d", ok);
  end
endmodule
