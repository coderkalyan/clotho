// 18.6.2: super.pre_randomize() and super.post_randomize() reach the hooks of a
// base class, also through a class between that defines none.
class Base;
  function void pre_randomize();
    $display("base pre");
  endfunction
  function void post_randomize();
    $display("base post");
  endfunction
endclass

class Silent extends Base;
endclass

class Chains extends Silent;
  function void pre_randomize();
    super.pre_randomize();
    $display("chains pre");
  endfunction
  function void post_randomize();
    super.post_randomize();
    $display("chains post");
  endfunction
endclass

module top;
  Chains p = new;
  int ok;

  initial begin
    ok = p.randomize();
    $display("ok=%0d", ok);
  end
endmodule
