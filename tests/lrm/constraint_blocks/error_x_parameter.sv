// A parameter that holds x is read by a constraint: an evaluation error (18.3, 18.5.12). randomize()
// returns 0, and a keeps its value 0.
module t;
  localparam logic [3:0] P = 4'bx;
  class C;
    rand bit [3:0] a;
    constraint k { a == P; }
  endclass

  C c;
  int ok;
  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d, a=%0d", ok, c.a);
  end
endmodule
