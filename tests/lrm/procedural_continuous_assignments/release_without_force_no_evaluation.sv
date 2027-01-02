// 10.6.2: a release that ends a force reestablishes the continuous or procedural
// assignment and evaluates it again. A force evaluates nothing of theirs, and a release of
// a variable that no force holds does nothing. `$time` and the count are no operands.
module top;
  logic [7:0] a = 0, u, w;
  int evals, base;
  function automatic logic [7:0] f(logic [7:0] x);
    evals++;
    return x + $time;
  endfunction
  assign u = f(a);
  initial assign w = a + $time;
  initial begin
    #10 base = evals;
    release u;                 // no force
    release w;
    #1  $display("%0d %0d %0d", u, w, evals - base);
    force u = 99;
    force w = 99;
    #1  $display("%0d %0d %0d", u, w, evals - base);
    release u;                 // 12
    release w;
    #1  $display("%0d %0d %0d", u, w, evals - base);
    release u;                 // the force has ended already
    release w;
    #1  $display("%0d %0d %0d", u, w, evals - base);
  end
endmodule
