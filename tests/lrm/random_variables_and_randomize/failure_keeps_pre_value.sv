// 18.6.3, 18.6.2: a failed call leaves the variables as pre_randomize() set them.
// The hook is ordinary code that has already run, and nothing undoes it.
class C;
  rand int x = 1;
  constraint none { x > 5; x < 5; }
  function void pre_randomize();
    x = 2;
  endfunction
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize();
    $display("ok=%0d x=%0d", ok, p.x);
  end
endmodule
