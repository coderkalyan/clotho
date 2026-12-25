// 18.6.2, 8.15: super.pre_randomize() and super.post_randomize() can be called
// from any method, here in a class without hooks of its own. They reach the hooks
// two levels up, once and for this object.
class Base;
  int id;
  function void pre_randomize();
    $display("base pre id=%0d", id);
  endfunction
  function void post_randomize();
    $display("base post id=%0d", id);
  endfunction
endclass

class Middle extends Base;
endclass

class Leaf extends Middle;
  function void run();
    super.pre_randomize();
    super.post_randomize();
  endfunction
endclass

module top;
  Leaf p = new;

  initial begin
    p.id = 4;
    p.run();
  end
endmodule
