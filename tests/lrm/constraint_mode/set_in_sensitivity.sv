// A set of a constraint block's mode reads no mode, so a process that is sensitive to it may make it
// (LRM 18.9). `always @*` turns the block off when g changes (LRM 9.4.2.2), and the query after that
// reads 0.
class A;
  rand bit [3:0] x;
  constraint c { x == 1; }
endclass

module top;
  A a;
  bit g;
  always @* if (g) a.c.constraint_mode(0);
  initial begin
    a = new;
    #1 g = 1;
    #1 $display("%0d", a.c.constraint_mode());
    $finish;
  end
endmodule
