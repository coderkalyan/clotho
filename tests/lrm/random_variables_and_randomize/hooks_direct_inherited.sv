// 18.6.2: a direct call of a hook on an object whose class does not define it
// reaches the definition two levels up, once and for this object.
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
endclass

module top;
  Leaf p = new;

  initial begin
    p.id = 3;
    p.pre_randomize();
    p.post_randomize();
  end
endmodule
