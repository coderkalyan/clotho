// A state variable that holds x is read by a constraint: an evaluation error (18.5.12). randomize()
// returns 0, and a keeps 7.
module t;
  class C;
    rand bit [3:0] a;
    logic [3:0] s;
    constraint k { a == s; }
  endclass

  initial begin
    C c = new;
    int ok;
    c.s = 4'bxxxx;
    c.a = 7;
    ok = c.randomize();
    $display("%0d %0d", ok, c.a);
  end
endmodule
