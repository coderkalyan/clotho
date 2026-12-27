// A bit-select reads only the bit it selects (11.5.1). v[3] is 0 here, and the x bits of v are not
// read, so y == 0 holds and the call returns 1.
module t;
  class C;
    rand int y;
    logic [3:0] v;
    constraint k { y == v[3]; }
  endclass

  initial begin
    C c = new;
    int r;
    c.v = 4'b0xx1;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
