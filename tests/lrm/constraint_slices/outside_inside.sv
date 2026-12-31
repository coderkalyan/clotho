// A slice that reaches outside its array is an evaluation error in a set too (18.5.12, ruling).
// The call returns 0 although d[3] exists and x could equal it, and x stays 1 (18.6.3).
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] d[] = '{5, 5, 6, 6};
    int p;
    constraint c { x inside {d[p +: 2]}; }
  endclass

  C c;

  task automatic show(int p);
    int ret;
    c.p = p;
    c.x = 1;
    ret = c.randomize();
    $display("d[%0d +: 2] returned %0d: %0d", p, ret, c.x);
  endtask

  initial begin
    c = new;
    show(3);
    show(2);
  end
endmodule
