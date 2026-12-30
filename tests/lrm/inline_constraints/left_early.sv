// A process killed in a pre_randomize() of a call with inline constraints ends the call,
// and later calls, also nested ones, run as usual (9.7, 18.6.2, 18.7).
module t;
  class Inner;
    rand bit [7:0] y;
  endclass

  class C;
    rand bit [7:0] x;
    process die;
    Inner i = new;
    int ok;
    function void pre_randomize();
      if (die != null) die.kill();
      ok = i.randomize() with { y == 3; };
    endfunction
  endclass

  C c = new;
  int ret;

  initial begin
    fork
      begin
        c.die = process::self();
        void'(c.randomize() with { x == 4; });
        $display("not reached");
      end
    join
    c.die = null;
    repeat (2) begin
      ret = c.randomize() with { x == 4; };
      $display("%0d %0d %0d %0d", ret, c.x, c.ok, c.i.y);
    end
  end
endmodule
