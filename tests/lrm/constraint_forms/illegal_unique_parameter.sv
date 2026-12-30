// A parameter has a name and a type but is not a variable.
module t;
  localparam bit [1:0] K = 2;

  class C;
    rand bit [1:0] a;
    constraint u { unique {a, K}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d, equal: %0d", ok, c.a == K);
  end
endmodule
