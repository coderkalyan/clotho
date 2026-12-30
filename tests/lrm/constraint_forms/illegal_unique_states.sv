// A 2-state and a 4-state type of the same size and sign are not equivalent (6.22.2).
module t;
  class C;
    rand logic [1:0] a;
    rand bit [1:0] b;
    constraint u { unique {a, b}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d, equal: %0d", ok, c.a == c.b);
  end
endmodule
