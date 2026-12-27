// A bit select of a packed struct member with the index 3 reads bit 3 of member a (11.5.1): a is 8'h08,
// so y == 1 holds, and the call returns 1.
module t;
  typedef struct packed { logic [7:0] a; logic [7:0] b; } S;
  class C;
    rand bit [3:0] y;
    S s = 16'h0800;
    bit signed [2:0] k = 3;
    constraint c { y == s.a[k]; }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
