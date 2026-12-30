// A handle of the caller is followed after pre_randomize(). In the first call it is null
// before the hook, and in the second one it refers to another object (18.6.2, 18.7).
module t;
  class Cfg;
    int lim;
  endclass

  Cfg cfg;

  class C;
    rand bit [15:0] x;
    int calls;

    function void pre_randomize();
      calls++;
      cfg = new;
      cfg.lim = 100 * calls;
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    repeat (2) begin
      ret = c.randomize() with { x == cfg.lim; };
      $display("returned %0d: %0d", ret, c.x);
    end
  end
endmodule
