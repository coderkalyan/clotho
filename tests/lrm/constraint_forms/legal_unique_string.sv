// Integral variables can be the members of a group even if none of them is random (18.5.4).
module t;
  class C;
    rand bit x;
    byte s, r;
    constraint u { unique {s, r}; }
  endclass

  C c;

  initial begin
    c = new;
    c.s = "a";
    c.r = "b";
    $display("returned %0d", c.randomize());
  end
endmodule
