// An element of a packed array is a part of a variable and not a variable.
module t;
  class C;
    rand bit [1:0][1:0] pa;
    rand bit [1:0] b;
    rand bit [3:0] d;
    constraint u { unique {pa[0], b}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d, equal: %0d", ok, c.pa[0] == c.b);
  end
endmodule
