// d[2] is an evaluation error while the array has two elements or none, and the
// array is not extended to make the element exist. If the read returned 0, the
// constraint would hold. With three elements the call succeeds.
module top;
  class C;
    rand bit [7:0] d[];
    constraint c { d[2] == 0; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.d = '{7, 8};
    ok = c.randomize();
    $display("two: ok=%0d size=%0d d=%0d %0d", ok, c.d.size(), c.d[0], c.d[1]);
    c.d.delete();
    ok = c.randomize();
    $display("none: ok=%0d size=%0d", ok, c.d.size());
    c.d = '{7, 8, 9};
    ok = c.randomize();
    $display("three: ok=%0d size=%0d d[2]=%0d", ok, c.d.size(), c.d[2]);
  end
endmodule
