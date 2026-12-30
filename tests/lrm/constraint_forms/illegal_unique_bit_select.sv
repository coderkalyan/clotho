// A bit-select is a part of a variable and not a variable, though its type is equivalent.
module t;
  class C;
    rand bit [1:0] v;
    rand bit b;
    constraint u { unique {v[0], b}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d, equal: %0d", ok, c.v[0] == c.b);
  end
endmodule
