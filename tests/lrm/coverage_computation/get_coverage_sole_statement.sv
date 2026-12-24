// 19.8: get_coverage() called through :: may be all there is in a procedure or function.
module t;
  int v;
  real x = -1;
  covergroup cg;
    cp: coverpoint v { bins b[] = {[0:1]}; }
  endgroup
  cg g = new;
  function real query();
    return cg::get_coverage();
  endfunction
  initial x = cg::get_coverage();
  initial begin
    #1 $display("initial %0.2f", x);
    g.sample();
    $display("function %0.2f", query());
  end
endmodule
