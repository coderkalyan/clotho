// The selected bit v[3] is x: the constraint reads an x value (18.3), which is an evaluation error
// (18.5.12). randomize() returns 0, and y keeps 9.
module t;
  class C;
    rand int y;
    logic [3:0] v;
    constraint k { y == v[3]; }
  endclass

  initial begin
    C c = new;
    int r;
    c.v = 4'bx001;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
