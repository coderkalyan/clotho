// A slice of an array can be in a unique group, unlike a value range (18.5.4).
module t;
  class C;
    rand int a;
    rand int v[3];
    constraint u { unique {a, v[1:2]}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d", ok);
  end
endmodule
