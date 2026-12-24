// 18.6.2: pre_randomize() and post_randomize() are not virtual, but randomize()
// is, so only a call by randomize() reaches the hooks of the object's class.
class Base;
  function void pre_randomize();
    $display("  base pre");
  endfunction
  function void post_randomize();
    $display("  base post");
  endfunction
endclass

class Derived extends Base;
  function void pre_randomize();
    $display("  derived pre");
  endfunction
  function void post_randomize();
    $display("  derived post");
  endfunction
endclass

module top;
  Derived d = new;
  Base b;
  int ok;

  initial begin
    b = d;
    $display("direct");
    b.pre_randomize();
    b.post_randomize();
    $display("randomize");
    ok = b.randomize();
    $display("ok=%0d", ok);
  end
endmodule
