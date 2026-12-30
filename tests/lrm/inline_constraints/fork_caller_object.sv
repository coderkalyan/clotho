// A call in a process that a method forks reads the members of the object whose method it
// is, also while the same method runs for another object (8.11, 9.3.2, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    int ret;
  endclass

  class Driver;
    C c;
    int lim;

    function new(int lim);
      this.lim = lim;
      c = new;
    endfunction

    task run();
      fork
        #1 c.ret = c.randomize() with { x == lim; };
      join
    endtask
  endclass

  Driver a, b;

  initial begin
    a = new(100);
    b = new(200);
    fork
      a.run();
      b.run();
    join
    $display("a: %0d, %0d", a.c.ret, a.c.x);
    $display("b: %0d, %0d", b.c.ret, b.c.x);
  end
endmodule
