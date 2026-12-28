// A name that is not in the identifier list does not refer to the object, also if the caller
// has no such name.
module t;
  class C;
    rand bit [15:0] x;
    int lim = 100;
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize() with (x) { x == lim; });
  end
endmodule
