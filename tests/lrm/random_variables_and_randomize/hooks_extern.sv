// 18.6.2, 8.24: randomize() calls the hooks of a class also when they are declared
// extern and their bodies stand outside the class.
class C;
  rand int x;
  extern function void pre_randomize();
  extern function void post_randomize();
endclass

function void C::pre_randomize();
  $display("pre");
endfunction

function void C::post_randomize();
  $display("post");
endfunction

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize();
    $display("ok=%0d", ok);
  end
endmodule
