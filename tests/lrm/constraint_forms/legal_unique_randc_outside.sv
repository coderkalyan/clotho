// A class with a randc variable can have a unique group that the variable is not in (18.5.4).
module t;
  class C;
    rand bit [1:0] a, d;
    randc bit [1:0] b;
    constraint u { unique {a, d}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d, equal: %0d", ok, c.a == c.d);
  end
endmodule
