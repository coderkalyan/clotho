// Two 4-state variables can be members. The x that an active one holds before the call is
// replaced and is no error (18.5.4, 18.3).
module t;
  class C;
    rand logic [1:0] a;
    rand logic [1:0] b;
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
