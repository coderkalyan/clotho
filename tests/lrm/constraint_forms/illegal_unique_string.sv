// A string is singular, but neither integral nor real, so it is not a member of a unique group.
module t;
  class C;
    rand bit x;
    string s, r;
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
