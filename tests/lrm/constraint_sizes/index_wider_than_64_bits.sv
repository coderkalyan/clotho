// An index is out of range whatever its width: a[w] with w = 2^64 + 1 selects no element
// of four, which is an evaluation error (LRM 18.5.7.1, 18.5.12), and randomize() returns 0
// and leaves the array as it was. So does the negative index.
module top;
  class C;
    bit [69:0] w = {6'd1, 64'd1};
    rand bit [3:0] a[];
    constraint s { a.size() == 4; }
    constraint c { a[w] == 7; }
  endclass

  class D;
    bit signed [69:0] w = {1'b1, 69'd1};
    rand bit [3:0] a[];
    constraint s { a.size() == 4; }
    constraint c { a[w] == 7; }
  endclass

  C c;
  D d;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d size=%0d", ok, c.a.size());
    d = new;
    ok = d.randomize();
    $display("ok=%0d size=%0d", ok, d.a.size());
  end
endmodule
