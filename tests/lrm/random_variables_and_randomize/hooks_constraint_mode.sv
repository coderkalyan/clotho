// 18.6.2, 18.9: a constraint_mode changed in pre_randomize() applies to the call
// in progress. With both constraints active there is no solution.
class C;
  rand int x;
  constraint nine { x == 9; }
  constraint five { x == 5; }
  function void pre_randomize();
    five.constraint_mode(0);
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
