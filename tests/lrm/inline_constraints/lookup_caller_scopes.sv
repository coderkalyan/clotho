// A name that the object does not have is resolved normally from the scope of the call: the
// block, the arguments of the task, then the module (18.7, 23.9).
module t;
  class C;
    rand bit [15:0] x, y, z;
  endclass

  int a = 1;
  int b = 2;
  int d = 3;

  task automatic run(C c, int b, int d);
    begin
      int d = 300;
      int ret;
      ret = c.randomize() with { x == a; y == b; z == d; };
      $display("returned %0d: %0d %0d %0d", ret, c.x, c.y, c.z);
    end
  endtask

  C c;

  initial begin
    c = new;
    run(c, 20, 30);
  end
endmodule
