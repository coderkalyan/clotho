// An x in an element that a slice does not contain is not in the constraint, and is no error
// (18.5.4, 18.3).
module t;
  class C;
    rand logic [1:0] x;
    logic [1:0] s[4];
    constraint u { unique {x, s[1:2]}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.s[0] = 'x;
    c.s[1] = 0;
    c.s[2] = 1;
    c.s[3] = 'x;
    ok = c.randomize();
    $display("returned %0d, x is 2 or 3: %0d", ok, c.x == 2 || c.x == 3);
  end
endmodule
