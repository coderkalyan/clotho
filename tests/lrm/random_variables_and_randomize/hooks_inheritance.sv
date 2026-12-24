// 18.6.2: a derived class without its own hook runs the inherited one. A hook
// that overrides it without calling it replaces it.
class Base;
  function void pre_randomize();
    $display("  base pre");
  endfunction
  function void post_randomize();
    $display("  base post");
  endfunction
endclass

class Silent extends Base;
endclass

class Skips extends Base;
  function void pre_randomize();
    $display("  skips pre");
  endfunction
  function void post_randomize();
    $display("  skips post");
  endfunction
endclass

module top;
  Silent silent = new;
  Skips skips = new;
  int ok;

  initial begin
    $display("silent");
    ok = silent.randomize();
    $display("skips");
    ok += skips.randomize();
    $display("ok=%0d", ok);
  end
endmodule
