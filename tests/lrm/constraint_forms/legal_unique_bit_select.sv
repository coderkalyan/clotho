// An element of an unpacked array of bits is a variable, unlike a bit of a vector (18.5.4).
module t;
  class C;
    rand bit v[1:0];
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
