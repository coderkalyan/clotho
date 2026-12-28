// A call with an inline block through a base class handle calls the hooks of the derived
// class, because randomize() is virtual (18.6.2, 18.7).
module t;
  class Base;
    rand bit [15:0] x;

    function void pre_randomize();
      $display("base pre");
    endfunction

    function void post_randomize();
      $display("base post %0d", x);
    endfunction
  endclass

  class Derived extends Base;
    function void pre_randomize();
      $display("derived pre");
    endfunction

    function void post_randomize();
      $display("derived post %0d", x);
    endfunction
  endclass

  Base b;
  Derived d;
  int ret;

  initial begin
    d = new;
    b = d;
    ret = b.randomize() with { x == 100; };
    $display("returned %0d", ret);
  end
endmodule
