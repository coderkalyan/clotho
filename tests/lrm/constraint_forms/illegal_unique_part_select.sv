// A part-select is a part of a variable and not a variable, though its type is equivalent.
module t;
  class C;
    rand bit [3:0] v;
    rand bit [1:0] w;
    constraint u { unique {v[1:0], w}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d, equal: %0d", ok, c.v[1:0] == c.w);
  end
endmodule
