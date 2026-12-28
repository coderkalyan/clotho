// An empty identifier list restricts the block too: no name in it refers to the object
// (18.7, syntax 18-10).
module t;
  class C;
    rand bit [15:0] x;
    constraint fixed { x == 900; }
  endclass

  C c;
  int x = 3;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with () { x == 3; };
    $display("caller's value: %0d, %0d", ret, c.x);
    ret = c.randomize() with () { x == 900; };
    $display("object's value: %0d", ret);
  end
endmodule
