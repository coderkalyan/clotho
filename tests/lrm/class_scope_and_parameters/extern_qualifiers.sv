// 8.24: the qualifiers of a method are those of its prototype.
module t;
  class P;
    extern virtual function string name();
    extern static function int twice(int x);
    extern local function int hidden();
    extern task pause(int d, output int o);
    function int reveal();
      return hidden();
    endfunction
  endclass

  function string P::name();
    return "P";
  endfunction : name

  function int P::twice(int x);
    return 2 * x;
  endfunction

  function int P::hidden();
    return 9;
  endfunction

  task P::pause(int d, output int o);
    #d;
    o = d + 1;
  endtask

  class Q extends P;
    extern virtual function string name();
  endclass

  function string Q::name();
    return "Q";
  endfunction

  P p;
  Q q = new;
  int got;

  initial begin
    p = q;
    $display("virtual %s", p.name());
    $display("static %0d", P::twice(4));
    $display("local %0d", p.reveal());
    p.pause(3, got);
    $display("task %0d at %0d", got, $time);
  end
endmodule
