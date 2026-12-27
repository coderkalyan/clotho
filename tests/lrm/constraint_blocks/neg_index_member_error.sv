// A bit select of a packed struct member with a negative index is out of range (11.5.1, 18.5.12).
// randomize() returns 0 with a report, and y keeps 9.
module t;
  typedef struct packed { logic [7:0] a; logic [7:0] b; } S;
  class C;
    rand bit [3:0] y;
    S s = 16'h8000;
    bit signed [2:0] k = -1;
    constraint c { y == s.a[k]; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
