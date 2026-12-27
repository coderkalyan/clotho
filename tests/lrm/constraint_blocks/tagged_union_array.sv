// A member of a tagged union that the tag does not select cannot be read (11.9), so a
// foreach over it is an evaluation error although its body reads nothing from it (18.5.12).
module top;
  typedef union tagged { bit [2:0] A; int N; } u_t;

  class C;
    rand bit [2:0] x;
    u_t u;
    constraint k { foreach (u.A[i]) x != i; }
  endclass

  C c;
  bit [7:0] seen;

  initial begin
    c = new;
    c.u = tagged N 5;
    $display("other tag: %0d", c.randomize());
    c.u = tagged A 0;
    repeat (200) if (c.randomize()) seen[c.x] = 1;
    $display("seen=%b", seen);
  end
endmodule
